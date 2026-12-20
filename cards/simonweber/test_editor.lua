-- Native NAV -> MENU -> URL -> stock PCE -> Done -> NAV round trip.
-- Guest memory is read-only evidence. All interactions use real pen inputs.
local run=assert(os.getenv('WEBER_EDITOR_RUN'))
local mem=manager.machine.devices[':maincpu'].spaces['program']
local log=assert(io.open(run..'/guest.log','w'))
local frame, phase, phase_at, marker, pen_release = 0,'boot',0,nil,nil
local expected_url, editor_seen, editor_stage_seen = nil,false,false
local auto_attempt_seen, last_return_stage, returned_at = false,nil,nil
-- This offline regression deliberately waits for the real RF call timeout.
-- 2100 frames is only 30 emulated seconds and used to kill a healthy dial
-- attempt halfway through its 60-second timeout. Keep a larger but bounded
-- budget for POST, registration and calling; no guest state is forced.
local phase_budgets={['return']=11200}
local type_a=os.getenv('WEBER_EDITOR_TYPE_A')=='1'
local keyboard_probe=os.getenv('WEBER_EDITOR_KEYBOARD_PROBE')=='1'
local pce_keys=dofile(assert(os.getenv('WEBER_PCE_KEYS')))
local keyboard_sample,keyboard_index,keyboard_base='abcxyz019',1,nil

local function note(value)
    log:write(string.format('frame %d %s\n',frame,value)); log:flush()
end
local function pen(x,y,down)
    manager.machine.ioport.ports[':PENX'].fields['Pen Native X / Window Y']:set_value(x)
    manager.machine.ioport.ports[':PENY'].fields['Pen Native Y / Window X']:set_value(y)
    manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(down)
end
local function tap(x,y)
    assert(not pen_release,'Overlapping test pen actions')
    pen(x,y,1); pen_release=frame+14
    note(string.format('pen %d %d',x,y))
end
local function text_at(address,limit)
    if address<0 or address+limit>=0x100000 then return '' end
    local result={}
    for i=0,limit-1 do
        local value=mem:read_u8(address+i)
        if value==0 then break end
        result[#result+1]=string.char(value)
    end
    return table.concat(result)
end
local function snapshot(name)
    local screen=manager.machine.screens[':screen']
    screen:snapshot(run..'/'..name..'.png')
    local pixels,w,h=screen:pixels()
    local raw=assert(io.open(run..'/'..name..'.bgrx','wb'))
    raw:write(pixels); raw:close()
    note(string.format('snapshot %s native %dx%d',name,w,h))
end
local function finish(ok,reason)
    snapshot(ok and 'finished' or 'failure')
    local output=assert(io.open(run..'/result.txt','w'))
    output:write((ok and 'PASS ' or 'FAIL ')..reason..'\n'); output:close()
    note((ok and 'PASS ' or 'FAIL ')..reason)
    manager.machine:exit()
    phase='finished'
end
local function object_at(candidate,id)
    local base=mem:read_u16(candidate+17)*16
    local table_address=base+mem:read_u16(candidate+41)
    if table_address<base or table_address+19*34>=base+65536 then return nil end
    for index=0,18 do
        local at=table_address+index*34
        if mem:read_u16(at)==id then return at,base end
    end
    return nil
end
local function object_text(at)
    local offset,segment=mem:read_u16(at+12),mem:read_u16(at+14)
    if offset==0 or segment==0 then return '' end
    return text_at(segment*16+offset,256)
end
local function find_browser(returning)
    for at=0x40000,0x9ff00 do
        if mem:read_u32(at)==0x4f4d4953 and mem:read_u32(at+4)==0x4245574e
            and mem:read_u32(at+8)==0x31305245 and mem:read_u8(at+12)==0 then
            local base=mem:read_u16(at+17)*16
            local stage=mem:read_u16(at+13)
            -- After PCE Done a new browser instance starts at 0 then enters
            -- 1..3 automatically. Observe that attempt, not just the final
            -- stage 5; the exited instance's stage 6 is never acceptable.
            if base<at and at-base<65536 and ((not returning and stage==0) or (returning and stage<=5)) then
                local menu=object_at(at,0x6f)
                local title=object_at(at,0x0e)
                if menu and title and object_text(title)=='SimonWeber'
                    and mem:read_u16(menu+8)>0 and mem:read_u16(menu+10)>0 then
                    return at
                end
            end
        end
    end
    return nil
end
local function tap_object(id)
    local at=marker and object_at(marker,id)
    if not at then finish(false,string.format('object %04x missing',id)); return false end
    local x,y,h,w=mem:read_u16(at+4),mem:read_u16(at+6),mem:read_u16(at+8),mem:read_u16(at+10)
    if h==0 or w==0 or x+h>640 or y>200 or y<w then
        finish(false,string.format('object %04x hidden/invalid geometry',id)); return false
    end
    local px,py=x+math.floor(h/2),y-math.floor(w/2)
    note(string.format('object %04x at %05x flags %04x geometry %d %d %d %d',
        id,at,mem:read_u16(at+2),x,y,h,w))
    tap(px,py)
    return true
end
local function find_editor_title()
    -- Unlike the app's command token "Web_address", this is PCE's original
    -- native title object after it has parsed the command and built its UI.
    for at=0x40000,0x9ff00,2 do
        if mem:read_u16(at)==0x0e and mem:read_u16(at+2)==8 then
            local label=object_text(at):lower()
            if label=='web address' or label=='web_address' then return at,label end
        end
    end
    -- PCE paints its header outside the usual NAV application title record.
    -- Its loaded, space-separated title is distinct from our "Web_address"
    -- launch token. Loading PCE may overwrite the departed browser's marker
    -- within one frame, so observing the transient stage=6 is informational.
    for at=0x40000,0x9ff00 do
        if mem:read_u32(at)==0x20626557 and text_at(at,32)=='Web address' then
            return at,'Web address'
        end
    end
    return nil
end
local function advance(next_phase)
    phase=next_phase; phase_at=frame; note('phase '..phase)
end

emu.register_frame_done(function()
    frame=frame+1
    if pen_release and frame>=pen_release then
        manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(0)
        pen_release=nil
    end
    if frame==4200 then tap(242,99) end -- Original clock-reset OK
    if frame==4500 then tap(620,70) end -- Mobile Office dock shortcut
    if frame==4750 then snapshot('mobile-office') end
    if frame==4900 then tap(500,49) end -- Original card application icon
    if frame==5300 then advance('browser') end
    if phase=='boot' or phase=='finished' then return end
    if frame-phase_at>(phase_budgets[phase] or 2100) or frame>23000 then
        finish(false,'timeout in '..phase); return
    end
    if frame%35~=0 or pen_release then return end

    if phase=='browser' then
        local candidate=find_browser(false)
        if candidate then
            marker=candidate
            note(string.format('browser marker %05x',marker))
            local status=object_at(marker,0x71)
            expected_url=status and object_text(status) or nil
            if not expected_url or expected_url=='' then finish(false,'browser address display empty'); return end
            note('initial address display '..expected_url)
            snapshot('browser-before')
            if tap_object(0x6f) then advance('menu') end
        end
    elseif phase=='menu' or phase=='returned-menu' then
        local base=mem:read_u16(marker+17)*16
        local menu_open=mem:read_u16(base+mem:read_u16(marker+37))
        local url_object=object_at(marker,0x65)
        -- Let NAV's periodic clock paint settle after a full menu redraw;
        -- the object state becomes available before that native clock tick.
        if menu_open==1 and url_object and mem:read_u16(url_object+8)>0 and frame-phase_at>=140 then
            local value=object_text(url_object)
            snapshot(phase=='menu' and 'browser-menu' or 'browser-return-menu')
            note('URL button label '..value)
            if phase=='returned-menu' then
                if value~='URL' then finish(false,'returned MENU URL action missing')
                elseif keyboard_probe then
                    if tap_object(0x65) then advance('keyboard-reopen') end
                else finish(true,(type_a or keyboard_probe) and 'native PCE typed real keys; Done restored edited URL; validation failed safely; MENU interactive'
                    or 'native PCE opened; Done auto-dialed, offline failure returned to interactive browser; address unchanged') end
            else
                if value~='URL' then finish(false,'MENU URL action missing'); return end
                if tap_object(0x65) then advance('editor') end
            end
        end
    elseif phase=='editor' then
        if mem:read_u16(marker+13)==6 then
            if not editor_stage_seen then note('browser entered editor stage 6') end
            editor_stage_seen=true
        end
        if frame-phase_at>=140 then
            local title,label=find_editor_title()
            if title then
                editor_seen=true
                note(string.format('native editor title %05x %s',title,label))
                snapshot('editor-loading')
                advance('editor-done')
            end
        end
    elseif phase=='editor-done' and frame-phase_at>=700 then
        -- PCE's title data becomes resident before its keyboard finishes
        -- drawing; retain a stable, visible editor frame before pressing Done.
        snapshot('native-editor')
        if keyboard_probe then
            tap(342,176)
            advance('keyboard-menu')
        elseif type_a then
            -- PCE starts with its insertion caret at the BEGINNING of a
            -- loaded file, so this deliberately makes the fake URL invalid.
            tap(510,170)
            advance('editor-typed')
        else
            tap(620,25) -- Stock PCE Done / back dock action; no text is changed.
            advance('return')
        end
    elseif phase=='keyboard-menu' and frame-phase_at>=210 then
        snapshot('native-keyboard-menu')
        tap(195,100)
        advance('keyboard-choice')
    elseif phase=='keyboard-choice' and frame-phase_at>=210 then
        snapshot('native-keyboard-choice')
        tap(195,100)
        advance('keyboard-standard')
    elseif phase=='keyboard-standard' and frame-phase_at>=350 then
        snapshot('native-keyboard-standard')
        keyboard_base=pce_keys.find_pce(mem)
        if pce_keys.mode(mem,keyboard_base)~='standard' then
            finish(false,'PCE did not select Standard lowercase keyboard'); return
        end
        advance('keyboard-type')
    elseif phase=='keyboard-type' and frame-phase_at>=70 then
        if keyboard_index<=#keyboard_sample then
            if pce_keys.mode(mem,keyboard_base)~='standard' then
                finish(false,'PCE keyboard changed during actual typing'); return
            end
            tap(pce_keys.ascii(keyboard_sample:sub(keyboard_index,keyboard_index)))
            keyboard_index=keyboard_index+1
            phase_at=frame
        else
            snapshot('native-keyboard-typed')
            advance('editor-typed')
        end
    elseif phase=='editor-typed' and frame-phase_at>=350 then
        snapshot('native-editor-typed')
        expected_url=(keyboard_probe and keyboard_sample or 'a')..expected_url
        if keyboard_probe then tap(pce_keys.done[1],pce_keys.done[2]) else tap(620,25) end
        advance('return')
    elseif phase=='return' and editor_seen and frame-phase_at>=140 then
        local candidate=find_browser(true)
        if candidate then
            marker=candidate
            local stage,error=mem:read_u16(marker+13),mem:read_u16(marker+15)
            if stage~=last_return_stage then
                note(string.format('returned browser marker %05x stage %d error %d BIOS ticks %d',
                    marker,stage,error,mem:read_u32(0x46c)))
                last_return_stage=stage
            end
            if stage>=1 and stage<=3 and not auto_attempt_seen then
                auto_attempt_seen=true
                snapshot('browser-auto-attempt')
            end
            if stage~=5 then return end
            local typed=type_a or keyboard_probe
            if not typed and not auto_attempt_seen then finish(false,'offline failure without observing automatic dial'); return end
            if (typed and error~=6) or (not typed and error~=2 and error~=3 and error~=5) then
                finish(false,'unexpected offline error '..error); return
            end
            -- stage=5 is published before NAV finishes painting the page.
            if not returned_at then returned_at=frame; return end
            if frame-returned_at<140 then return end
            local status=object_at(marker,0x71)
            local value=status and object_text(status) or nil
            -- The complete typed value is checked in FAT12 by the runner;
            -- the address display intentionally abbreviates a long sample.
            if not keyboard_probe and value~=expected_url then finish(false,'address display did not reflect editing'); return end
            snapshot('browser-after')
            -- The 60-second offline timeout can also expire the original
            -- backlight timer. Wake with an inert title touch before testing
            -- MENU, since the wake touch is intentionally consumed by BIOS.
            tap(18,180)
            advance('return-awake')
        end
    elseif phase=='return-awake' and frame-phase_at>=140 then
        if tap_object(0x6f) then advance('returned-menu') end
    elseif phase=='keyboard-reopen' and frame-phase_at>=1000 then
        local base=pce_keys.find_pce(mem)
        local mode=pce_keys.mode(mem,base)
        note('PCE keyboard after new editor launch '..tostring(mode))
        snapshot('native-keyboard-reopened')
        if mode~='standard' then finish(false,'Standard keyboard selection did not survive editor relaunch')
        else
            -- PCE moves an open document to its native state-file format.
            -- Always finish editing before exiting MAME, so DOS restores
            -- the text filename that our host-side FAT12 check will read.
            tap(pce_keys.done[1],pce_keys.done[2])
            advance('keyboard-close')
        end
    elseif phase=='keyboard-close' and frame-phase_at>=1000 then
        local candidate=find_browser(true)
        if candidate and mem:read_u16(candidate+13)==5 then
            finish(true,'native Standard keyboard typed fake ASCII; Done saved and returned; selection persisted on relaunch')
        end
    end
end,'weber_native_editor_roundtrip')
