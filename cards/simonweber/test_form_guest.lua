-- Real native controls/PCE. Memory is read only; never inject field values.
local run=assert(os.getenv('WEBER_FORM_RUN'))
local mem=manager.machine.devices[':maincpu'].spaces['program']
local log=assert(io.open(run..'/guest.log','w'))
local frame,phase,since,marker,release=0,'boot',0,nil,nil
local inline=os.getenv('WEBER_FORM_INLINE')=='1'
manager.machine.video.throttled=false
local function note(s) log:write(frame..' '..s..'\n');log:flush() end
local function capture(s)
    local screen=manager.machine.screens[':screen']
    screen:snapshot(run..'/'..s..'.png')
    local f=assert(io.open(run..'/'..s..'.bgrx','wb'));f:write(screen:pixels());f:close()
end
local function tap(x,y)
    manager.machine.ioport.ports[':PENX'].fields['Pen Native X / Window Y']:set_value(x)
    manager.machine.ioport.ports[':PENY'].fields['Pen Native Y / Window X']:set_value(y)
    manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(1)
    release=frame+14;note('tap '..x..' '..y)
end
local function text(at,n)
    local t={};for i=0,n-1 do local b=mem:read_u8(at+i);if b==0 then break end;t[#t+1]=string.char(b) end
    return table.concat(t)
end
local function find()
    for at=0x40000,0x9ff00 do
        if mem:read_u32(at)==0x4f4d4953 and mem:read_u32(at+4)==0x4245574e and mem:read_u32(at+8)==0x31305245 and mem:read_u8(at+12)==0 then
            local base=mem:read_u16(at+17)*16
            if base<at and at-base<65536 and mem:read_u16(at+13)<=6 then return at end
        end
    end
end
local function object(id)
    local base=mem:read_u16(marker+17)*16
    local objects=base+mem:read_u16(marker+41)
    for i=0,50 do local p=objects+34*i;if mem:read_u16(p)==id and mem:read_u16(p+8)>1 then return p end end
end
local function click_action(kind,index)
    local base=mem:read_u16(marker+17)*16
    local kinds=base+mem:read_u16(marker+43)
    local indices=base+mem:read_u16(marker+45)
    for i=0,31 do
        if mem:read_u8(kinds+i)==kind and mem:read_u8(indices+i)==index then
            local p=object(0x80+i)
            if p then
                local x=mem:read_u16(p+4)+math.floor(mem:read_u16(p+8)/2)
                local y=mem:read_u16(p+6)-math.floor(mem:read_u16(p+10)/2)
                note('inline kind '..kind..' index '..index..' object '..(0x80+i))
                tap(x,y);return
            end
        end
    end
    error('Missing inline action '..kind..' '..index)
end
local function click(id)
    local p=assert(object(id),'missing object '..id)
    tap(mem:read_u16(p+4)+math.floor(mem:read_u16(p+8)/2),mem:read_u16(p+6)-math.floor(mem:read_u16(p+10)/2))
end
local function advance(s) phase=s;since=frame;note('phase '..s) end
local function finish(ok,s)
    capture(ok and 'success' or 'failure')
    local f=assert(io.open(run..'/result.txt','w'));f:write((ok and 'PASS ' or 'FAIL ')..s);f:close()
    note(s);phase='done';manager.machine:exit()
end
local function body()
    local base=mem:read_u16(marker+17)*16
    return text(base+mem:read_u16(marker+19),8192)
end
emu.register_frame_done(function()
    frame=frame+1
    if release and frame>=release then manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(0);release=nil end
    if frame==4200 then tap(242,99) end
    if frame==4500 then tap(620,70) end
    if frame==4900 then tap(500,49) end
    if frame==5300 then marker=find();assert(marker,'missing browser');manager.machine.video.throttled=true;advance('load') end
    if phase=='boot' or phase=='done' or release or frame%35~=0 then return end
    if frame-since>5600 or frame>29000 then finish(false,'timeout '..phase);return end
    if phase=='load' then click(0x64);advance('response')
    elseif phase=='response' and mem:read_u16(marker+13)==4 then
        if not body():find('Local login fixture',1,true) then finish(false,'wrong login page');return end
        advance('response-ready')
    elseif phase=='response-ready' and frame-since>=210 then
        capture('form-page')
        if inline then click_action(1,0);advance('notice') else click(0x6f);advance('menu') end
    elseif phase=='menu' and frame-since>=210 then click(0x70);advance('form')
    elseif phase=='form' and frame-since>=210 then
        capture('form-fields');click(0x68);advance('notice')
    elseif phase=='notice' and frame-since>=350 then
        capture('edit-warning');tap(418,40);advance('editor') -- Help panel's own Back arrow
    elseif phase=='editor' and frame-since>=1000 then
        capture('native-editor');tap(620,25);advance('return')
    elseif phase=='return' and frame-since>=700 then
        local candidate=find()
        if candidate then
            marker=candidate
            local base=mem:read_u16(marker+17)*16
            if mem:read_u16(base+mem:read_u16(marker+37))==(inline and 0 or 2) and mem:read_u16(marker+13)==4 then
                if inline then advance('inline-return')
                else capture('restored-form');click(0x65);advance('password') end
            end
        end
    elseif phase=='inline-return' and frame-since>=210 then
        capture('restored-form')
        if body():find('fake-key',1,true) then finish(false,'password leaked into rendered page');return end
        click_action(2,0);advance('submit-start')
    elseif phase=='password' and frame-since>=210 then
        local p=object(0x65)
        local label=text(mem:read_u16(p+14)*16+mem:read_u16(p+12),64)
        if label~='password\n********' then finish(false,'password label not masked: '..label);return end
        capture('masked-password');click(0x69);advance('submit-start')
    elseif phase=='submit-start' and mem:read_u16(marker+13)~=4 then advance('submitted')
    elseif phase=='submitted' and mem:read_u16(marker+13)==4 then
        if not body():find('Session accepted',1,true) then finish(false,'login fixture not accepted');return end
        advance('submitted-ready')
    elseif phase=='submitted-ready' and frame-since>=210 then
        capture('session-accepted')
        if inline then click_action(0,0);advance('private-start') else click(0x6f);advance('private-menu') end
    elseif phase=='private-menu' and frame-since>=210 then click(0x68);advance('private-link')
    elseif phase=='private-link' and frame-since>=210 then click(0x64);advance('private-start')
    elseif phase=='private-start' and mem:read_u16(marker+13)~=4 then advance('private')
    elseif phase=='private' and mem:read_u16(marker+13)==4 then
        if not body():find('Private page after redial',1,true) then finish(false,'cookie lost after redial');return end
        advance('private-ready')
    elseif phase=='private-ready' and frame-since>=210 then
        capture('private');click(0x6f);advance('url-menu')
    elseif phase=='url-menu' and frame-since>=210 then click(0x65);advance('url-editor')
    elseif phase=='url-editor' and frame-since>=1000 then
        capture('url-editor');tap(620,25);advance('url-return')
    elseif phase=='url-return' and frame-since>=210 then
        local candidate=find()
        if candidate then marker=candidate;if mem:read_u16(marker+13)>=1 then advance('url-auto') end end
    elseif phase=='url-auto' and mem:read_u16(marker+13)==4 then
        if not body():find('Private page after redial',1,true) then finish(false,'URL Done failed automatic visit');return end
        advance('url-settled')
    elseif phase=='url-settled' and frame-since>=210 then
        finish(true,'native GET form, PCE resume, masked label, session across redial, URL Done automatically visits')
    end
end,'weber_form_guest')
