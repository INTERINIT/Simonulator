-- Empty form regression: real pen input, read-only test metadata, fake values.
local run=assert(os.getenv('WEBER_EMPTY_RUN'))
local mem=manager.machine.devices[':maincpu'].spaces['program']
local log=assert(io.open(run..'/guest.log','w'))
local frame,phase,since,marker,release=0,'boot',0,nil,nil
local edit_index=0
manager.machine.video.throttled=false
local function note(s) log:write(frame..' '..s..'\n');log:flush() end
local function capture(s)
    manager.machine.screens[':screen']:snapshot(run..'/'..s..'.png')
end
local function tap(x,y)
    assert(not release,'Overlapping test pen actions')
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
local function click(id)
    local p=assert(object(id),'missing object '..id)
    tap(mem:read_u16(p+4)+math.floor(mem:read_u16(p+8)/2),mem:read_u16(p+6)-math.floor(mem:read_u16(p+10)/2))
end
local function click_field(index)
    local base=mem:read_u16(marker+17)*16
    local kinds=base+mem:read_u16(marker+43)
    local indices=base+mem:read_u16(marker+45)
    for i=0,31 do
        if mem:read_u8(kinds+i)==1 and mem:read_u8(indices+i)==index and object(0x80+i) then click(0x80+i);return end
    end
    error('Missing inline field '..index)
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
local function check_layout(expected_full)
    local base=mem:read_u16(marker+17)*16
    return mem:read_u16(base+mem:read_u16(marker+29))==expected_full
        and mem:read_u16(base+mem:read_u16(marker+37))==0
end
emu.register_frame_done(function()
    frame=frame+1
    if release and frame>=release then manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(0);release=nil end
    if frame==4200 then tap(242,99) end -- Clock-reset OK.
    if frame==4500 then tap(620,70) end -- Mobile Office dock shortcut.
    if frame==4900 then tap(500,49) end -- Card application icon.
    if frame==5300 then marker=find();assert(marker,'missing browser');manager.machine.video.throttled=true;advance('load') end
    if phase=='boot' or phase=='done' or release or frame%35~=0 then return end
    if frame-since>5600 or frame>30000 then finish(false,'timeout '..phase);return end
    if phase=='load' then click(0x64);advance('response')
    elseif phase=='response' and mem:read_u16(marker+13)==4 then
        if not body():find('Empty field fixture',1,true) then finish(false,'wrong page');return end
        advance('response-ready')
    elseif phase=='response-ready' and frame-since>=210 then
        capture('form-page');click_field(0);advance('notice')
    elseif phase=='notice' and frame-since>=350 then
        capture('edit-warning');tap(418,40);advance('editor') -- Native help Back.
    elseif phase=='editor' and frame-since>=1000 then
        capture('native-editor-'..edit_index)
        tap(510,170);advance('typed-a') -- Stock predictive keyboard's lowercase a.
    elseif phase=='typed-a' and frame-since>=350 then
        capture('native-editor-after-a-'..edit_index);tap(620,25);advance('return') -- Native Done.
    elseif phase=='return' and frame-since>=700 then
        local candidate=find()
        if candidate then
            marker=candidate
            if mem:read_u16(marker+13)==4 then
                local page=body()
                note('rendered fake body '..page)
                capture('restored-'..edit_index)
                if not check_layout(edit_index==0 and 0 or 1) then
                    finish(false,'reading layout not restored');return
                end
                if edit_index==0 then
                    if not page:find('\n a\n',1,true) then finish(false,'empty account did not accept a');return end
                    edit_index=1;click(0x6b);advance('second-field')
                elseif edit_index==1 then
                    if not page:find('\n ********\n',1,true) or page:find('(empty)',1,true) then
                        finish(false,'empty password not edited/masked');return
                    end
                    if not page:find('\n a\n',1,true) then finish(false,'account lost after editing password');return end
                    edit_index=2;click_field(0);advance('editor')
                else
                    finish(page:find('\n aa\n',1,true)~=nil and page:find('\n ********\n',1,true)~=nil,
                        'normal empty account, Full empty password, repeat editing, masked password, preserved reading layout')
                end
            end
        end
    elseif phase=='second-field' and frame-since>=210 then
        capture('full-before-password');click_field(1);advance('editor')
    end
end,'weber_empty_form')
