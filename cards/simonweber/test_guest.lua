-- End-to-end test through native pen input; observes memory but never patches it.
local run = os.getenv('WEBER_TEST_RUN')
local frame, marker, last_stage = 0, nil, -1
local follow = os.getenv('WEBER_TEST_FOLLOW') == '1'
local hotplug = os.getenv('WEBER_TEST_HOTPLUG') == '1'
local fullscreen = os.getenv('WEBER_TEST_FULLSCREEN') == '1'
local view_at = nil
local follow_at, phase = nil, 0
local last_progress, progress_capture = -1, 0
manager.machine.video.throttled = false
local log = assert(io.open(run..'/guest.log', 'w'))
local mem = manager.machine.devices[':maincpu'].spaces['program']
local function object(id)
    if not marker then return nil end
    local base=mem:read_u16(marker+17)*16
    local table=base+mem:read_u16(marker+41)
    for i=0,63 do
        local p=table+i*34
        local key,height=mem:read_u16(p),mem:read_u16(p+8)
        if key==0 and height==0 then break end
        if key==id and height>1 then
            return mem:read_u16(p+4),mem:read_u16(p+6),height,mem:read_u16(p+10)
        end
    end
    log:write(string.format('missing control %x at %d\n',id,frame)); log:flush()
end
local function tap_id(at,id)
    if frame==at then
        local x,y,h,w=object(id)
        if x then
            manager.machine.ioport.ports[':PENX'].fields['Pen Native X / Window Y']:set_value(x+math.floor(h/2))
            manager.machine.ioport.ports[':PENY'].fields['Pen Native Y / Window X']:set_value(y-math.floor(w/2))
            manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(1)
        end
    elseif frame==at+14 then
        manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(0)
    end
end
local function capture(name)
    manager.machine.screens[':screen']:snapshot(run..'/'..name..'.png')
    local data=manager.machine.screens[':screen']:pixels()
    local raw=assert(io.open(run..'/'..name..'.bgrx','wb'))
    raw:write(data); raw:close()
end
local function tap(at, x, y)
    if frame == at or frame == at+14 then
        manager.machine.ioport.ports[':PENX'].fields['Pen Native X / Window Y']:set_value(x)
        manager.machine.ioport.ports[':PENY'].fields['Pen Native Y / Window X']:set_value(y)
        manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(frame == at and 1 or 0)
    end
end
emu.register_frame_done(function()
    frame = frame+1
    if frame == 5300 then manager.machine.video.throttled = true end
    tap(4200,242,99)
    tap(4500,620,70)
    tap(4900,500,49)
    tap_id(5500,0x64)
    if follow_at then
        if hotplug and frame==follow_at+50 then
            local field=manager.machine.ioport.ports[':MODEM_ADAPTER'].fields['RJ11 Modem Adapter']
            field.user_value = phase==1 and 1 or 0
            log:write('adapter '..tostring(field.user_value)..'\n'); log:flush()
        end
        if not hotplug then
            tap_id(follow_at+100,0x6f)
            tap_id(follow_at+200,0x68)
            tap_id(follow_at+300,0x6f)
            tap_id(follow_at+400,0x68)
        end
        tap_id(follow_at+(hotplug and 300 or 500),0x64)
    end
    if view_at then
        tap_id(view_at+100,0x6b)
        tap_id(view_at+300,0x70) -- Large Text enabled
        tap_id(view_at+500,0x6f) -- Menu temporarily restores native chrome
        tap_id(view_at+700,0x0d) -- Native Dock Back restores large-text fullscreen
        tap_id(view_at+900,0x70) -- Large Text disabled
        tap_id(view_at+1100,0x6b)
        -- MENU intentionally has no duplicate Back item; use native Dock.
        tap_id(view_at+1300,0x6f)
        tap_id(view_at+1500,0x0d)
        for i,offset in ipairs({1400,1600}) do
            if frame==view_at+offset then
                local base=mem:read_u16(marker+17)*16
                log:write('normal-menu '..i..' state '..mem:read_u16(base+mem:read_u16(marker+37))..'\n'); log:flush()
                capture('normal-menu-'..i)
            end
        end
        -- Check a full-screen native clock minute without consuming wall time.
        tap_id(view_at+1700,0x6b)
        if frame==view_at+1800 then manager.machine.video.throttled=false end
        if frame==view_at+6800 then capture('full-after-minute') end
        -- The stock backlight timeout consumes the first touch as wake-up.
        -- Wake on blank paper, then deliberately press Full a second time.
        tap(view_at+6900,400,100)
        tap_id(view_at+7000,0x6b)
        if frame==view_at+7200 then
            capture('restored-after-minute')
            local base=mem:read_u16(marker+17)*16
            local view=mem:read_u16(base+mem:read_u16(marker+29))
            log:write('restored-after-minute view '..view..'\n'); log:flush()
        end
    end
    if view_at and marker then
        for i,offset in ipairs({200,400,600,800,1000,1200}) do
            if frame==view_at+offset then
                local base=mem:read_u16(marker+17)*16
                local view=mem:read_u16(base+mem:read_u16(marker+29))
                local zoom=mem:read_u16(base+mem:read_u16(marker+31))
                local menu=mem:read_u16(base+mem:read_u16(marker+37))
                log:write(string.format('view-test %d view %d zoom %d menu %d\n',i,view,zoom,menu)); log:flush()
                local table=base+mem:read_u16(marker+41)
                log:write(string.format('layout-test %d rows %d large-flags %x large-icon %x clock-height %d dock-height %d\n',
                    i,mem:read_u8(base+mem:read_u16(marker+35)),mem:read_u16(table+15*34+2),
                    mem:read_u16(table+15*34+24),mem:read_u16(table+5*34+8),mem:read_u16(table+8)));
                log:flush()
                capture('view-'..i)
            end
        end
    end
    if frame == 5400 then
        for a=0x40000,0x9ff00 do
            if mem:read_u32(a)==0x4f4d4953 and mem:read_u32(a+4)==0x4245574e and mem:read_u32(a+8)==0x31305245 and mem:read_u8(a+12)==0 then
                local segment=mem:read_u16(a+17)
                if segment*16 < a and a-segment*16 < 65536 then marker=a end
            end
        end
        log:write('marker ',tostring(marker),'\n'); log:flush()
        capture('before')
    end
    if marker and frame%14==0 then
        local base=mem:read_u16(marker+17)*16
        local progress=mem:read_u16(base+mem:read_u16(marker+39))
        if progress~=last_progress then
            log:write(string.format('progress %d frame %d\n',progress,frame)); log:flush()
            last_progress=progress
        end
        if progress>=25 and progress_capture==0 then
            capture('progress-quarter'); progress_capture=1
        elseif progress>=60 and progress_capture==1 then
            capture('progress-middle'); progress_capture=2
        end
    end
    if marker and frame%70==0 then
        local stage=mem:read_u16(marker+13)
        local err=mem:read_u16(marker+15)
        if fullscreen and not view_at and stage==4 then view_at=frame end
        if follow and phase==0 and stage==4 then
            manager.machine.screens[':screen']:snapshot(run..'/home.png')
            follow_at=frame
            phase=1
        elseif (phase==1 or phase==3) and stage>=1 and stage<=3 then
            phase=phase+1
        elseif hotplug and phase==2 and stage==4 then
            manager.machine.screens[':screen']:snapshot(run..'/landline.png')
            follow_at=frame
            phase=3
        end
        if stage==4 and stage~=last_stage then
            local base=mem:read_u16(marker+17)*16
            local mode=mem:read_u8(base+mem:read_u16(marker+27))
            log:write('completed route '..mode..'\n'); log:flush()
        end
        if stage~=last_stage then
            log:write(string.format('frame %d stage %d error %d\n',frame,stage,err)); log:flush()
            last_stage=stage
            capture('stage-'..stage)
        end
        if frame%700==0 then
            local cpu=manager.machine.devices[':maincpu']
            log:write(string.format('observe stage %d error %d PC %x ticks %x\n',stage,err,cpu.state['PC'].value,mem:read_u32(0x46c))); log:flush()
        end
        if (stage==4 and (not follow or phase==(hotplug and 4 or 2))) or stage==5 then
            if frame%700==0 and (not fullscreen or (view_at and frame>view_at+7200)) then
                if stage==4 then
                    capture('final-page') -- stage=4 is set before NAV finishes painting
                    local base=mem:read_u16(marker+17)*16
                    for i,name in ipairs({'document.txt','received.html'}) do
                        local source=base+mem:read_u16(marker+19+(i-1)*4)
                        local length=mem:read_u16(base+mem:read_u16(marker+21+(i-1)*4))
                        local output=assert(io.open(run..'/'..name,'wb'))
                        for offset=0,length-1 do output:write(string.char(mem:read_u8(source+offset))) end
                        output:close()
                    end
                end
                manager.machine:exit()
            end
        end
    end
    if frame%1400==0 then
        local cpu=manager.machine.devices[':maincpu']
        log:write(string.format('frame %d PC %x\n',frame,cpu.state['PC'].value)); log:flush()
    end
    if frame==19000 then
        manager.machine.screens[':screen']:snapshot(run..'/timeout.png')
        manager.machine:exit()
    end
end,'frame')
