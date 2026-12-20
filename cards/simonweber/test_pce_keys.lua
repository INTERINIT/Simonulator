-- Read-only stock PCE keyboard observation and real-pen coordinates.
-- Test utility, not code injected into PCE or the guest. Callers own pen
-- press/release scheduling and MUST NOT log or screenshot private input.
local keys={}

-- Native PANEL coordinates: long axis 0..639, reversed short axis 0..199.
-- Standard is drawn sideways even if MAME's presentation stays portrait.
-- Do not rotate these coordinates to follow the visible Standard keyboard.
local rows={{'1234567890',78},{'qwertyuiop',105},
            {'asdfghjkl',132},{'zxcvbnm',159}}
local letters={}
for _,row in ipairs(rows) do
    for i=1,#row[1] do letters[row[1]:sub(i,i)]={31+48*(i-1),row[2]} end
end
letters["'"]={511,105};letters['-']={559,105}
letters['_']={511,132};letters[';']={463,132}
letters[',']={367,159};letters['.']={415,159};letters['?']={463,159}
letters[' ']={271,186}

function keys.ascii(character)
    assert(type(character)=='string' and #character==1,'Expected one ASCII character')
    local point=assert(letters[character],'Unsupported unshifted Standard key')
    return point[1],point[2]
end

keys.done={607,186}
keys.backspace={607,78}
keys.shift={31,186}
keys.caps={79,186}
keys.predictakey_menu={342,176}
-- These two menus have their first item at the same native coordinates.
keys.choose_keyboards={195,100}
keys.choose_standard={195,100}

local version='Personal Communicator Note Pad/Editor Version 1.02'
local function match(mem,at,value)
    for i=1,#value do if mem:read_u8(at+i-1)~=value:byte(i) then return false end end
    return true
end

function keys.find_pce(mem)
    for at=0x40000,0x9ff00 do
        if mem:read_u32(at)==0x73726550 and match(mem,at,version) then
            local base=at-0xcb94
            if base>=0x40000 and base%16==0 and
                mem:read_u16(base+0xd22)==base/16 then
                return base
            end
        end
    end
    return nil
end

-- Evidence: unmodified PCE load-image 553A..56A6 selects DS:D20/D22.
-- Reject unknown versions/layouts rather than click with guessed geometry.
function keys.mode(mem,base)
    if not base or not match(mem,base+0xcb94,version) or
        mem:read_u16(base+0xd22)~=base/16 then return nil end
    local template=mem:read_u16(base+0xd20)
    if template==0x204c then return 'standard' end
    if template==0x28f4 then return 'standard-shift' end
    if template==0x319c then return 'standard-caps' end
    if template==0x11ba or template==0x1512 then return 'predictakey' end
    if template==0x186a then return 'number-pad' end
    if template==0x1c4a then return 'navigation' end
    return nil
end

-- Return a real-touch plan; the caller must schedule release plus repaint
-- settling (the regression uses 14-frame holds and 210 frames per menu).
-- Re-read mode afterwards and only type when it reports 'standard'.
function keys.standard_steps(mode)
    if mode=='standard' then return {} end
    if mode=='standard-shift' then return {keys.shift} end
    if mode=='standard-caps' then return {keys.caps} end
    if mode=='predictakey' or mode=='number-pad' or mode=='navigation' then
        return {keys.predictakey_menu,keys.choose_keyboards,keys.choose_standard}
    end
    error('Unknown PCE layout: refusing to guess a keyboard position')
end

return keys
