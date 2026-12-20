-- Local POST fixture only. All editing uses the original keyboard/pen path.
local run=assert(os.getenv('WEBER_POST_RUN'))
local mem=manager.machine.devices[':maincpu'].spaces['program']
local log=assert(io.open(run..'/guest.log','w'))
local frame,phase,since,marker,release=0,'boot',0,nil,nil
local stress=os.getenv('WEBER_POST_STRESS')=='1'
local stress_cycle=0
local refresh_only=os.getenv('WEBER_REFRESH_ONLY')=='1'
local refresh_target=tonumber(os.getenv('WEBER_REFRESH_COUNT')) or 3
local refresh_done=0
local refresh_full=os.getenv('WEBER_REFRESH_FULL')=='1'
local assert_no_stripes=os.getenv('WEBER_NO_STRIPES')=='1'
local cpu=manager.machine.devices[':maincpu']
local bank_log,io_log,io_tap=nil,nil,nil
local cga={index=0,mode=-1,mode_b=-1,regs={}}
local bank_episode,bank_images,bank_last_image=nil,0,-1000
manager.machine.video.throttled=false
local function note(s) log:write(frame..' '..s..'\n');log:flush() end
local function capture(s) manager.machine.screens[':screen']:snapshot(run..'/'..s..'.png') end
local function pc()
    return (cpu.state['CS'] or cpu.state['PS']).value,(cpu.state['IP'] or cpu.state['PC']).value
end
local function graphic_evidence(name)
    local cs,ip=pc()
    local out=assert(io.open(run..'/'..name..'-graphics.txt','w'))
    out:write(string.format('frame=%d phase=%s CS:IP=%04x:%04x cga=%02x mode_b=%02x crtc_start=%02x%02x reverse=%02x\n',
        frame,phase,cs,ip,cga.mode,cga.mode_b,cga.regs[12] or 0,cga.regs[13] or 0,cga.regs[0xc2] or 0))
    local entry=mem:read_u16(0x266)*16+mem:read_u16(0x264)
    if mem:read_u8(entry+9)==0xbd then
        local segment=mem:read_u16(entry+10)
        local base=segment*16
        out:write(string.format('NAV resident DS=%04x background_mode=%02x\n',segment,mem:read_u8(base+0xc9)))
        for _,offset in ipairs({0x5591,0x5593,0x5595,0x5597,0x6029,0x602b,0x6031,0x6033}) do
            out:write(string.format('%04x=%04x\n',offset,mem:read_u16(base+offset)))
        end
        out:write('bitmap_header=')
        for n=0,15 do out:write(string.format('%02x',mem:read_u8(base+0x5afa+n))) end
        out:write('\n')
    end
    out:close()
    -- Only the 16 KiB CGA display banks, never program/account memory.
    local raw=assert(io.open(run..'/'..name..'-cga.bin','wb'))
    local bytes={}
    for at=0xb8000,0xbbfff do bytes[#bytes+1]=string.char(mem:read_u8(at)) end
    raw:write(table.concat(bytes));raw:close()
end
if refresh_only then
    bank_log=assert(io.open(run..'/cga-banks.csv','w'))
    bank_log:write('frame,phase,stage,zero_even,ff_even,zero_odd,ff_odd,mode,mode_b,cs,ip\n')
    io_log=assert(io.open(run..'/cga-io.csv','w'))
    io_log:write('frame,port,value,cs,ip\n')
    local writes=0
    io_tap=cpu.spaces['io']:install_write_tap(0x3d0,0x3df,'weber_readonly_cga_trace',function(address,data,mask)
        for byte=0,1 do
            if (mask & (0xff << (byte*8)))~=0 then
                local port=address+byte
                local value=(data >> (byte*8)) & 0xff
                local reg=port & 15
                if reg==0 or reg==2 or reg==4 or reg==6 then cga.index=value
                elseif reg==1 or reg==3 or reg==5 or reg==7 then cga.regs[cga.index]=value
                elseif reg==8 then cga.mode=value
                elseif reg==14 then cga.mode_b=value end
                if writes<20000 then
                    local cs,ip=pc()
                    io_log:write(string.format('%d,%04x,%02x,%04x,%04x\n',frame,port,value,cs,ip));io_log:flush()
                    writes=writes+1
                end
            end
        end
        -- Returning nil leaves the original hardware write untouched.
    end)
end
local function inspect_banks()
    if not refresh_only or not marker or frame%5~=0 then return end
    local stage=mem:read_u16(marker+13)
    if stage<1 or stage>4 then return end
    local counts={{0,0},{0,0}}
    for row=20,179 do
        local bank=row & 1
        local base=0xb8000+bank*0x2000+math.floor(row/2)*80
        for column=25,54 do
            local value=mem:read_u8(base+column)
            if value==0 then counts[bank+1][1]=counts[bank+1][1]+1
            elseif value==255 then counts[bank+1][2]=counts[bank+1][2]+1 end
        end
    end
    local cs,ip=pc()
    bank_log:write(string.format('%d,%s,%d,%d,%d,%d,%d,%d,%d,%04x,%04x\n',frame,phase,stage,
        counts[1][1],counts[1][2],counts[2][1],counts[2][2],cga.mode,cga.mode_b,cs,ip));bank_log:flush()
    -- Each bank has 80 rows * 30 bytes. Opposed mostly-black/white banks
    -- become alternating vertical columns after Simon's portrait rotation.
    local contrast=(counts[1][1]>1800 and counts[2][2]>1800)
        or (counts[2][1]>1800 and counts[1][2]>1800)
    if contrast and not bank_episode then bank_episode=frame;note('CGA bank contrast began') end
    if contrast and bank_images<20 and frame-bank_last_image>=10 then
        bank_images=bank_images+1;bank_last_image=frame
        local name=string.format('stripe-%02d-frame-%d',bank_images,frame)
        capture(name);graphic_evidence(name)
    elseif not contrast and bank_episode then
        note('CGA bank contrast ended duration_frames='..(frame-bank_episode));bank_episode=nil
        if bank_images<20 then
            bank_images=bank_images+1
            local name=string.format('stripe-end-%02d-frame-%d',bank_images,frame)
            capture(name);graphic_evidence(name)
        end
    end
end
local function tap(x,y)
    assert(not release,'Overlapping pen actions')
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
local function click_action(kind,index)
    local base=mem:read_u16(marker+17)*16
    local kinds=base+mem:read_u16(marker+43)
    local indices=base+mem:read_u16(marker+45)
    for i=0,31 do
        if mem:read_u8(kinds+i)==kind and mem:read_u8(indices+i)==index and object(0x80+i) then
            click(0x80+i);return
        end
    end
    error('Missing inline action '..kind..'/'..index)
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
local function accepted()
    return body():find('Fake message posted',1,true) and body():find('message: a',1,true)
end
emu.register_frame_done(function()
    frame=frame+1
    if release and frame>=release then manager.machine.ioport.ports[':PEN'].fields['Touch Screen / Stylus']:set_value(0);release=nil end
    if frame==4200 then tap(242,99) end -- Stock clock warning OK.
    if frame==4500 then tap(620,70) end -- Stock Mobile Office dock shortcut.
    if frame==4900 then tap(500,49) end -- Card application icon.
    if frame==5300 then marker=find();assert(marker,'missing browser');manager.machine.video.throttled=true;advance('load') end
    inspect_banks()
    if phase=='boot' or phase=='done' or release or frame%35~=0 then return end
    if frame-since>7000 or frame>(stress and 65000 or 28000) then finish(false,'timeout '..phase);return end
    if phase=='load' then click(0x64);advance('response')
    elseif phase=='response' and mem:read_u16(marker+13)==4 then
        if not body():find('Local POST room',1,true) then finish(false,'wrong room page');return end
        advance('response-ready')
    elseif phase=='response-ready' and frame-since>=210 then
        if refresh_only then
            refresh_done=refresh_done+1;capture('refresh-only-'..refresh_done)
            if refresh_done==refresh_target then
                note('CGA contrast snapshots='..bank_images)
                finish(not assert_no_stripes or bank_images==0,'bounded refresh-only CGA bank monitor completed')
            elseif refresh_full and refresh_done==2 then
                click(0x6b);advance('refresh-full-settle')
            else
                click(0x64);advance('response-again')
            end
        else
            capture('post-room-empty');click_action(1,0);advance('notice')
        end
    elseif phase=='response-again' and mem:read_u16(marker+13)~=4 then advance('response')
    elseif phase=='refresh-full-settle' and frame-since>=210 then
        capture('refresh-full-before-load');click(0x64);advance('response-again')
    elseif phase=='notice' and frame-since>=350 then
        capture('edit-warning');tap(418,40);advance('editor')
    elseif phase=='editor' and frame-since>=1000 then
        capture('native-empty-message');tap(510,170);advance('typed-a')
    elseif phase=='typed-a' and frame-since>=350 then
        capture('native-message-a');tap(620,25);advance('return')
    elseif phase=='return' and frame-since>=700 then
        local candidate=find()
        if candidate then
            marker=candidate
            if mem:read_u16(marker+13)==4 then
                if not body():find('\n a\n',1,true) then finish(false,'PCE message value not restored');return end
                local base=mem:read_u16(marker+17)*16
                if mem:read_u16(base+mem:read_u16(marker+37))~=0 then finish(false,'PCE did not return to reading');return end
                advance('restored-ready')
            end
        end
    elseif phase=='restored-ready' and frame-since>=210 then
        capture('post-room-message-a');click_action(2,0);advance('post-start')
    elseif phase=='post-start' then
        if mem:read_u16(marker+13)~=4 then advance('posting')
        elseif accepted() then advance('posted-ready') end
    elseif phase=='posting' and mem:read_u16(marker+13)==4 then
        if not accepted() then finish(false,'POST/303 result not shown');return end
        advance('posted-ready')
    elseif phase=='posting' and mem:read_u16(marker+13)==5 then finish(false,'POST browser error')
    elseif phase=='posted-ready' and frame-since>=210 then
        capture('post-redirect-result');click(0x64);advance('refresh-start')
    elseif phase=='refresh-start' and mem:read_u16(marker+13)~=4 then advance('refreshing')
    elseif phase=='refreshing' and mem:read_u16(marker+13)==4 then
        if not accepted() then finish(false,'Refresh lost redirected result');return end
        advance('refreshed-ready')
    elseif phase=='refreshing' and mem:read_u16(marker+13)==5 then finish(false,'Refresh browser error')
    elseif phase=='refreshed-ready' and frame-since>=210 then
        capture('refreshed-normal');click(0x6b);advance('full-check')
    elseif phase=='full-check' and frame-since>=210 then
        local base=mem:read_u16(marker+17)*16
        if mem:read_u16(base+mem:read_u16(marker+29))~=1 or not accepted() then
            finish(false,'Full reflow changed posted result');return
        end
        capture('refreshed-full');click(0x6b);advance('normal-check')
    elseif phase=='normal-check' and frame-since>=210 then
        local base=mem:read_u16(marker+17)*16
        if mem:read_u16(base+mem:read_u16(marker+29))~=0 or not accepted() then
            finish(false,'Normal reflow changed posted result');return
        end
        if stress then
            stress_cycle=1;capture('stress-initial-normal');click(0x64);advance('stress-load-start')
        else
            finish(true,'native empty message edit preserved POST, one encoded submit, 303 GET and Refresh without repost')
        end
    elseif phase=='stress-load-start' and mem:read_u16(marker+13)~=4 then advance('stress-load')
    elseif phase=='stress-load' and mem:read_u16(marker+13)==4 then
        if not accepted() then finish(false,'Stress refresh changed posted result');return end
        advance('stress-loaded')
    elseif phase=='stress-load' and mem:read_u16(marker+13)==5 then finish(false,'Stress refresh browser error')
    elseif phase=='stress-loaded' and frame-since>=210 then
        capture('stress-'..stress_cycle..'-normal');click(0x6b);advance('stress-full')
    elseif phase=='stress-full' and frame-since>=210 then
        capture('stress-'..stress_cycle..'-full');click(0x70);advance('stress-large')
    elseif phase=='stress-large' and frame-since>=210 then
        capture('stress-'..stress_cycle..'-large');click(0x66);advance('stress-page2')
    elseif phase=='stress-page2' and frame-since>=210 then
        capture('stress-'..stress_cycle..'-page2');click(0x66);advance('stress-page3')
    elseif phase=='stress-page3' and frame-since>=210 then
        capture('stress-'..stress_cycle..'-page3');click(0x67);advance('stress-prev')
    elseif phase=='stress-prev' and frame-since>=210 then click(0x67);advance('stress-top')
    elseif phase=='stress-top' and frame-since>=210 then
        capture('stress-'..stress_cycle..'-large-top');click(0x70);advance('stress-small')
    elseif phase=='stress-small' and frame-since>=210 then click(0x6b);advance('stress-normal')
    elseif phase=='stress-normal' and frame-since>=210 then
        capture('stress-'..stress_cycle..'-back-normal');click_action(1,0);advance('stress-notice')
    elseif phase=='stress-notice' and frame-since>=350 then
        capture('stress-'..stress_cycle..'-notice');tap(418,40);advance('stress-editor')
    elseif phase=='stress-editor' and frame-since>=1000 then
        capture('stress-'..stress_cycle..'-editor');tap(620,25);advance('stress-return')
    elseif phase=='stress-return' and frame-since>=700 then
        local candidate=find()
        if candidate then
            marker=candidate
            if mem:read_u16(marker+13)==4 then
                local base=mem:read_u16(marker+17)*16
                if not accepted() or not body():find('\n a\n',1,true)
                    or mem:read_u16(base+mem:read_u16(marker+29))~=0
                    or mem:read_u16(base+mem:read_u16(marker+31))~=0
                    or mem:read_u16(base+mem:read_u16(marker+37))~=0 then
                    finish(false,'Stress editor did not preserve reading state');return
                end
                capture('stress-'..stress_cycle..'-restored')
                if stress_cycle==3 then
                    finish(true,'one native POST; long page, links, four fields and three refresh/full/large/paging/PCE cycles')
                else
                    stress_cycle=stress_cycle+1;click(0x64);advance('stress-load-start')
                end
            end
        end
    end
end,'weber_post_form')
