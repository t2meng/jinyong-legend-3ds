-- Automated button input and observations for the emulator test only.
local secondBoot = false
local keys = {}
local originalMenu, originalHorizontal = ShowMenu, ShowMenu2
function WaitKey()
    return table.remove(keys,1) or VK_RETURN
end
function ShowMenu(items,...)
    if items[1][1]=="重新开始" then
        secondBoot = hasSave(1)
        if secondBoot then
            assert(items[2][3]==1)
            keys = {VK_DOWN,VK_RETURN}
        end
    end
    return originalMenu(items,...)
end
local originalNewGame, originalDraw = NewGame, DrawString
local preview, rolls
function NewGame()
    rolls = 0
    preview = {}
    local label
    DrawString = function(x,y,text,color,size)
        if color==C_RED then
            label = text
        elseif color==C_WHITE and label then
            preview[label] = text:match("^%s*(.-)%s*$")
            label = nil
        end
        return originalDraw(x,y,text,color,size)
    end
    originalNewGame()
    DrawString = originalDraw
    preview = nil
    assert(rolls==2)
end
function ShowMenu2(items,...)
    if items[1][1]=="是 " and preview then
        local p = JY.Person[0]
        for _,label in ipairs({"资质","生命增长","特殊兵器"}) do
            assert(preview[label]==tostring(p[label]),label)
        end
        assert(preview["抗毒"]==tostring(p["抗毒能力"]))
        assert(preview["内力性质"]==(p["内力性质"]==0 and "阴" or "阳"))
        rolls = rolls + 1
        preview = {}
        keys = rolls==1 and {VK_RETURN} or {VK_LEFT,VK_RETURN}
    end
    return originalHorizontal(items,...)
end
local function snapshot(name)
    local p = JY.Person[0]
    local f = assert(io.open(SavePath..name..".txt","wb"))
    for offset=0,CC.PersonSize-2,2 do
        f:write(string.format("%04x",Byte.getu16(JY.Data_Person,offset)))
    end
    f:write("\n")
    for _,key in ipairs({"生命","生命最大值","内力","内力最大值","资质","左右互搏","内力性质","攻击力","防御力","轻功"}) do
        f:write(key,"=",tostring(p[key]),"\n")
    end
    for slot=1,6 do
        f:write("slot",slot,"=",p["武功"..slot],",",p["武功等级"..slot],"\n")
    end
    assert(f:close())
    lib.CommitSave()
end
local originalSave = SaveRecord
function SaveRecord(id)
    assert(id==1 and not secondBoot)
    snapshot("before")
    originalSave(id)
end
function Game_Cycle()
    if secondBoot then
        assert(JY.Status==GAME_FIRSTMMAP)
        snapshot("after")
    else
        assert(JY.Status==GAME_SMAP)
        Menu_SaveRecord()
        assert(hasSave(1))
        local f=assert(io.open(SavePath.."saved.ok","wb"))
        f:write("slot 1"); f:close(); lib.CommitSave()
    end
end
