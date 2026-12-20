-- Opt-in account verification. Only real pen inputs; guest memory is read-only.
-- No screenshot, RAM dump, field values, typed coordinates, URLs or cookies
-- are written. The Python harness removes the private card and NVRAM on exit.
local run=assert(os.getenv('WEBER_LIVE_RUN'))
local account=assert(os.getenv('WEBER_LIVE_ACCOUNT'))
local password=assert(os.getenv('WEBER_LIVE_PASSWORD'))
local nickname=assert(os.getenv('WEBER_LIVE_NICKNAME'))
local field_offset=assert(tonumber(os.getenv('WEBER_LIVE_FIELDS')))
local link_offset=assert(tonumber(os.getenv('WEBER_LIVE_LINKS')))
local link_count_offset=assert(tonumber(os.getenv('WEBER_LIVE_LINK_COUNT')))
local keys=dofile(assert(os.getenv('WEBER_LIVE_KEYS')))
local mem=manager.machine.devices[':maincpu'].spaces['program']
local frame,phase,since,marker,release=0,'boot',0,nil,nil
local field_index,character_index,pce=0,1,nil
manager.machine.video.throttled=false
local function advance(name)
    phase=name;since=frame
    local f=assert(io.open(run..'/status.txt','w'));f:write(name);f:close()
end
local function tap(x,y)
    manager.machine.ioport.ports[':PENX'].fields['Pen Native X / Window Y']:set_value(x)
    manager.machine.ioport.ports[':PENY'].fields['Pen Native Y / Window X']:set_value(y)
    manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(1)
    release=frame+14
end
local function point(value) tap(value[1],value[2]) end
local function text(at,count)
    local out={}
    for i=0,count-1 do local byte=mem:read_u8(at+i);if byte==0 then break end;out[#out+1]=string.char(byte) end
    return table.concat(out)
end
local function find_browser()
    for at=0x40000,0x9ff00 do
        if mem:read_u32(at)==0x4f4d4953 and mem:read_u32(at+4)==0x4245574e and
                mem:read_u32(at+8)==0x31305245 and mem:read_u8(at+12)==0 then
            local base=mem:read_u16(at+17)*16
            if base<at and at-base<65536 and mem:read_u16(at+13)<=5 then return at end
        end
    end
end
local function base() return mem:read_u16(marker+17)*16 end
local function body()
    local length=mem:read_u16(base()+mem:read_u16(marker+21))
    return text(base()+mem:read_u16(marker+19),math.min(length,8192))
end
local function empty_field(index)
    local at=base()+field_offset+index*130
    local name=index==0 and 'account' or 'password'
    assert(mem:read_u8(at)==index and text(at+2,32)==name and mem:read_u8(at+34)==0,
        'Unexpected field metadata or prefilled value')
end
local function object(id)
    local objects=base()+mem:read_u16(marker+41)
    for i=0,50 do
        local at=objects+34*i
        if mem:read_u16(at)==id and mem:read_u16(at+8)>1 then return at end
    end
end
local function click(id)
    local at=assert(object(id),'Missing UI object')
    tap(mem:read_u16(at+4)+math.floor(mem:read_u16(at+8)/2),
        mem:read_u16(at+6)-math.floor(mem:read_u16(at+10)/2))
end
local function action(kind,index)
    local kinds=base()+mem:read_u16(marker+43)
    local indices=base()+mem:read_u16(marker+45)
    for i=0,31 do
        if mem:read_u8(kinds+i)==kind and mem:read_u8(indices+i)==index and object(0x80+i) then
            click(0x80+i);return true
        end
    end
    return false
end
local function link(path)
    for i=0,mem:read_u8(base()+link_count_offset)-1 do
        local href=text(base()+link_offset+i*256,256)
        if href:find(path,1,true) and action(0,i) then return true end
    end
    return false
end
local function finish(ok,reason)
    local f=assert(io.open(run..'/result.txt','w'))
    f:write((ok and 'PASS ' or 'FAIL ')..reason);f:close()
    account='';password='';advance('done');manager.machine:exit()
end
local function keyboard()
    pce=keys.find_pce(mem)
    local mode=keys.mode(mem,pce)
    if mode=='standard' then character_index=1;advance('typing')
    elseif mode=='predictakey' then point(keys.predictakey_menu);advance('keyboard-menu')
    else finish(false,'Unsupported original keyboard mode') end
end

local function step()
    frame=frame+1
    if release and frame>=release then
        manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(0);release=nil
    end
    if frame==4200 then tap(242,99) end
    if frame==4500 then tap(620,70) end
    if frame==4900 then tap(500,49) end
    if frame==5300 then
        marker=assert(find_browser(),'Browser missing');manager.machine.video.throttled=true;advance('load')
    end
    if phase=='boot' or phase=='done' or release or frame%35~=0 then return end
    if frame-since>8400 or frame>39000 then finish(false,'Timeout in '..phase);return end
    local elapsed=frame-since
    if phase=='load' then click(0x64);advance('login-page')
    elseif phase=='login-page' then
        if mem:read_u16(marker+13)==5 then finish(false,'Login page fetch failed')
        elseif mem:read_u16(marker+13)==4 then advance('login-ready') end
    elseif phase=='login-ready' and elapsed>=210 then
        empty_field(0)
        assert(action(1,0),'Empty account field missing');advance('notice')
    elseif phase=='notice' and elapsed>=350 then tap(418,40);advance('editor')
    elseif phase=='editor' and elapsed>=1000 then keyboard()
    elseif phase=='keyboard-menu' and elapsed>=210 then point(keys.choose_keyboards);advance('keyboard-choice')
    elseif phase=='keyboard-choice' and elapsed>=210 then point(keys.choose_standard);advance('standard-ready')
    elseif phase=='standard-ready' and elapsed>=350 then
        pce=keys.find_pce(mem)
        assert(keys.mode(mem,pce)=='standard','Standard keyboard did not open')
        character_index=1;advance('typing')
    elseif phase=='typing' and elapsed>=70 then
        assert(keys.mode(mem,pce)=='standard','Unexpected keyboard mode while typing')
        local value=field_index==0 and account or password
        if character_index<=#value then
            tap(keys.ascii(value:sub(character_index,character_index)))
            character_index=character_index+1;since=frame
        else point(keys.done);advance('editor-return') end
    elseif phase=='editor-return' and elapsed>=700 then
        local candidate=find_browser()
        if candidate then
            marker=candidate
            if mem:read_u16(marker+13)==4 then
                local value=text(base()+field_offset+field_index*130+34,96)
                local expected=field_index==0 and account or password
                if value~=expected then finish(false,'Native typed field did not round-trip');return end
                if field_index==0 then field_index=1;advance('second-field')
                else
                    if body():find(password,1,true) then finish(false,'Password rendered in clear text');return end
                    account='';password='';advance('submit-ready')
                end
            end
        end
    elseif phase=='second-field' and elapsed>=210 then
        empty_field(1)
        assert(action(1,1),'Empty password field missing');advance('editor')
    elseif phase=='submit-ready' and elapsed>=210 then assert(action(2,0),'Submit missing');advance('submit-start')
    elseif phase=='submit-start' and mem:read_u16(marker+13)~=4 then advance('login-response')
    elseif phase=='login-response' then
        local stage=mem:read_u16(marker+13)
        if stage==5 then finish(false,'Submitted login returned a network error')
        elseif stage==4 then
            if not body():find(nickname,1,true) then finish(false,'Authenticated nickname not found');return end
            advance('home-ready')
        end
    elseif phase=='home-ready' and elapsed>=210 then
        if link('/user/setting/index') then advance('settings-start') else click(0x66);since=frame end
    elseif phase=='settings-start' and mem:read_u16(marker+13)~=4 then advance('settings-response')
    elseif phase=='settings-response' then
        if mem:read_u16(marker+13)==5 then finish(false,'Settings fetch failed')
        elseif mem:read_u16(marker+13)==4 then advance('settings-ready') end
    elseif phase=='settings-ready' and elapsed>=210 then
        if link('/user/setting/operate/changeLang/EN') then advance('english-start')
        else click(0x66);since=frame end
    elseif phase=='english-start' and mem:read_u16(marker+13)~=4 then advance('english-response')
    elseif phase=='english-response' then
        if mem:read_u16(marker+13)==5 then finish(false,'English preference request failed')
        elseif mem:read_u16(marker+13)==4 then advance('english-ready') end
    elseif phase=='english-ready' and elapsed>=210 then
        -- Recognize returned English account settings, not an arbitrary 200
        -- JSON/error document. The local fixture has a separate fixed marker.
        local page=body()
        assert((page:find('Change username',1,true) and page:find('Change password',1,true)) or
            (page:find('English',1,true) and page:find('Local fixture only',1,true)),
            'English settings response was not recognized')
        finish(true,'empty native keyboard fields -> login -> nickname settings -> English preference')
    end
end
emu.register_frame_done(function()
    local ok=pcall(step)
    if not ok then finish(false,'Native UI test assertion failed in '..phase) end
end,'weber_live_login')
