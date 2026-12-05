
// 主程序
// 本程序为游泳的鱼编写。
// 版权所无，您可以以任何方式使用代码
  

#include <stdio.h>
#include <errno.h>
#include <time.h>
#include <sys/stat.h>

#include "jymain.h"
#include "diagnostics.h"

// 全程变量

SDL_Surface* g_Surface=NULL;    // 游戏使用的视频表面
Uint32 g_MaskColor32=0x706020;      // 透明色

int g_Rotate=0;              //屏幕是否旋转

int g_ScreenW=640 ;          // 屏幕宽高
int g_ScreenH=480 ;
int g_ScreenBpp=16 ;         // 屏幕色深
int g_FullScreen=0;
int g_EnableSound=1;         // 声音开关 0 关闭 1 打开
int g_MusicVolume=32;           // 音乐声音大小
int g_SoundVolume=32;           // 音效声音大小

int g_XScale=18;             //贴图x,y方向一半大小
int g_YScale=9;

//各个地图绘制时xy方向需要多绘制的余量。保证可以全部显示
int g_MMapAddX;              
int g_MMapAddY;
int g_SMapAddX;
int g_SMapAddY;
int g_WMapAddX;
int g_WMapAddY;

int g_MAXCacheNum=1000;     //最大缓存数量

int g_LoadFullS=1;          //是否全部加载S文件
int g_LoadMMapType=0;          //是否全部加载M文件
int g_LoadMMapScope=0;       
int g_PreLoadPicGrp=1;      //是否预先加载贴图文件的grp

static int IsDebug=0;         //是否打开跟踪文件

static char JYMain_Lua[255];  //lua主函数

#ifdef JY_CLZR
#define SD_SAVE_DIR "sdmc:/3ds/canglong-zhuri-saves"
#else
#define SD_SAVE_DIR "sdmc:/3ds/jinyong-legend-saves"
#endif
static bool nativeSave;

static int LogLuaCrash(lua_State *L)
{
    if (restartRequested) return 0;
    const char *trace = luaL_checkstring(L, 1);
    diagnosticsCrash("\nLua error:\n");
    diagnosticsCrash(trace);
    diagnosticsCrash("\n");
    diagnosticsLog("ERROR", trace);
    return 0;
}

static int CommitSave(lua_State *L)
{
    if (nativeSave && R_FAILED(archiveCommitSaveData("save")))
        return luaL_error(L, "Could not commit game save");
    return 0;
}

//定义的lua接口函数名
const struct luaL_reg jylib [] = {
      {"Debug", HAPI_Debug},
      {"CommitSave", CommitSave},
      {"LogCrash", LogLuaCrash},

      {"GetKey", HAPI_GetKey},
      {"EnableKeyRepeat", HAPI_EnableKeyRepeat},

      {"Delay", HAPI_Delay},
      {"GetTime", HAPI_GetTime},
  
      {"CharSet", HAPI_CharSet},
      {"DrawStr", HAPI_DrawStr},

      
      {"SetClip",HAPI_SetClip},
      {"FillColor", HAPI_FillColor},
      {"Background", HAPI_Background},
      {"DrawRect", HAPI_DrawRect},

      {"ShowSurface", HAPI_ShowSurface},
      {"ShowSlow", HAPI_ShowSlow},

      {"PicInit", HAPI_PicInit},
      {"PicGetXY", HAPI_GetPicXY},
      {"PicLoadCache", HAPI_LoadPic},
      {"PicLoadFile", HAPI_PicLoadFile},

      {"FullScreen", HAPI_FullScreen},

      {"LoadPicture", HAPI_LoadPicture},

      {"PlayMIDI", HAPI_PlayMIDI},
      {"PlayWAV", HAPI_PlayWAV},
      {"PlayMPEG", HAPI_PlayMPEG},
      
	  {"LoadMMap", HAPI_LoadMMap},
      {"DrawMMap", HAPI_DrawMMap},
      {"GetMMap", HAPI_GetMMap},
	  {"UnloadMMap", HAPI_UnloadMMap},
 
      {"LoadSMap", HAPI_LoadSMap},
      {"SaveSMap", HAPI_SaveSMap},
      {"GetS", HAPI_GetS},
      {"SetS", HAPI_SetS},
      {"GetD", HAPI_GetD},
      {"SetD", HAPI_SetD},
      {"DrawSMap", HAPI_DrawSMap},

      {"LoadWarMap", HAPI_LoadWarMap},
      {"GetWarMap", HAPI_GetWarMap},
      {"SetWarMap", HAPI_SetWarMap},
      {"CleanWarMap", HAPI_CleanWarMap},

      {"DrawWarMap", HAPI_DrawWarMap},

      {NULL, NULL}
    };
 
 

const struct luaL_reg bytelib [] = {
      {"create", Byte_create},
      {"loadfile", Byte_loadfile},
      {"savefile", Byte_savefile},
      {"get16", Byte_get16},
      {"set16", Byte_set16},
      {"getu16", Byte_getu16},
      {"setu16", Byte_setu16},
      {"get32", Byte_get32},
      {"set32", Byte_set32},
      {"getstr", Byte_getstr},
      {"setstr", Byte_setstr},
	  {NULL, NULL}
};




bool restartRequested;

static void LogStartupResult(const char *operation, Result rc)
{
    char message[96];
    snprintf(message, sizeof(message), "%s: 0x%08lX", operation, (unsigned long)(u32)rc);
    diagnosticsLog("BOOT", message);
}

// 主程序
int main(int argc, char *argv[])
{
	lua_State *pL_main;

    diagnosticsInit();
    bool homebrew = envIsHomebrew();
    Result rc = homebrew ? romfsInit() : romfsMountFromCurrentProcess("romfs");
    if (R_FAILED(rc)) {
        LogStartupResult("mount RomFS", rc);
        return 1;
    }
    diagnosticsLog("BOOT", "RomFS mounted");

    if (!homebrew) {
        FS_Path empty = fsMakePath(PATH_EMPTY, "");
        rc = archiveMount(ARCHIVE_SAVEDATA, empty, "save");
        if (R_FAILED(rc)) LogStartupResult("mount title save", rc);
        // Format only an explicitly unformatted archive, never an existing save.
        if (R_FAILED(rc) && R_DESCRIPTION(rc) == 340) {
            rc = FSUSER_FormatSaveData(ARCHIVE_SAVEDATA, empty, 49152, 8, 64, 17, 67, false);
            if (R_SUCCEEDED(rc)) rc = archiveMount(ARCHIVE_SAVEDATA, empty, "save");
            if (R_FAILED(rc)) LogStartupResult("initialize title save", rc);
        }
        nativeSave = R_SUCCEEDED(rc);
    }
    if (!nativeSave) {
        mkdir("sdmc:/3ds", 0777);
        if (mkdir(SD_SAVE_DIR, 0777) < 0 && errno != EEXIST) {
            diagnosticsLog("ERROR", "Cannot create " SD_SAVE_DIR);
            romfsExit();
            return 1;
        }
    }
    diagnosticsLog("BOOT", nativeSave ? "Save path: save:/" : "Save path: " SD_SAVE_DIR "/");

	//初始化lua
	pL_main=lua_open();
    luaL_openlibs(pL_main);

    Lua_Config(pL_main,CONFIG_FILE);        //读取lua配置文件，设置参数

    diagnosticsLog("BOOT", "Lua configuration loaded");
    InitSDL();           //初始化SDL

	InitGame();          //初始化游戏数据

	LoadMB(HZMB_FILE);  //加载汉字字符集转换码表
 

    for (;;) {
        restartRequested = false;
        Lua_Main(pL_main);
        lua_close(pL_main);
        ExitGame();
        if (!restartRequested) break;
#ifdef __3DS__
        SetMapPosition(-1, -1);
#endif
        JY_PlayMIDI("");
        JY_SetClip(0, 0, 0, 0);
        pL_main = lua_open();
        if (!pL_main) break;
        luaL_openlibs(pL_main);
        Lua_Config(pL_main, CONFIG_FILE);
    }

    if (nativeSave) archiveUnmount("save");
    ExitSDL();
    romfsExit();        //退出SDL 

    return 0;
}


//Lua主函数
int Lua_Main(lua_State *pL_main)
{
	int result=0; 
 
    lua_pushstring(pL_main, nativeSave ? "save:/" : SD_SAVE_DIR "/");
    lua_setglobal(pL_main, "SavePath");

    //注册lua函数
    luaL_register(pL_main,"lib", jylib);
    luaL_register(pL_main, "Byte", bytelib);
 
	//加载lua文件
    result=luaL_loadfile(pL_main,JYMain_Lua);
    switch(result){
    case LUA_ERRSYNTAX:
        JY_Error("load lua file %s error: syntax error!\n",JYMain_Lua);
        break;
    case LUA_ERRMEM:
        JY_Error("load lua file %s error: memory allocation error!\n",JYMain_Lua);
        break;
    case LUA_ERRFILE:
        JY_Error("load lua file %s error: can not open file!\n",JYMain_Lua);
        break;    
    }
    
	result=lua_pcall(pL_main, 0, LUA_MULTRET, 0);
    
    //调用lua的主函数JY_Main    
   	lua_getglobal(pL_main,"JY_Main");
	result=lua_pcall(pL_main,0,0,0);

	return 0;
}


//Lua读取配置信息
int Lua_Config(lua_State *pL,const char *filename)
{
	int result=0; 
 
	//加载lua配置文件
    result=luaL_loadfile(pL,filename);
    switch(result){
    case LUA_ERRSYNTAX:
        JY_Error("load lua file %s error: syntax error!\n",filename);
        break;
    case LUA_ERRMEM:
        JY_Error("load lua file %s error: memory allocation error!\n",filename);
        break;
    case LUA_ERRFILE:
        JY_Error("load lua file %s error: can not open file!\n",filename);
        break;    
    }

	result=lua_pcall(pL, 0, LUA_MULTRET, 0);

    lua_getglobal(pL,"CONFIG");            //读取config定义的值
	g_Rotate=getfield(pL,"Rotate");
	g_ScreenW=getfield(pL,"Width");
	g_ScreenH= getfield(pL, "Height");
	g_ScreenBpp=  getfield(pL, "bpp");
	g_FullScreen= getfield(pL, "FullScreen");
	g_XScale=  getfield(pL, "XScale");
 	g_YScale=  getfield(pL, "YScale");
    g_EnableSound =getfield(pL, "EnableSound");
    IsDebug =getfield(pL, "Debug");
    g_MMapAddX =getfield(pL, "MMapAddX");
    g_MMapAddY =getfield(pL, "MMapAddY");
    g_SMapAddX =getfield(pL, "SMapAddX");
    g_SMapAddY =getfield(pL, "SMapAddY");
    g_WMapAddX =getfield(pL, "WMapAddX");
    g_WMapAddY =getfield(pL, "WMapAddY");
    g_SoundVolume =getfield(pL, "SoundVolume");
    g_MusicVolume =getfield(pL, "MusicVolume");

    g_MAXCacheNum =getfield(pL, "MAXCacheNum");
    g_LoadFullS =getfield(pL, "LoadFullS");
    g_LoadMMapType =getfield(pL, "LoadMMapType");
    g_LoadMMapScope =getfield(pL, "LoadMMapScope");
    g_PreLoadPicGrp =getfield(pL, "PreLoadPicGrp");
  
     getfieldstr(pL,"JYMain_Lua",JYMain_Lua);

	return 0;
}


//读取lua表中的整型
int getfield(lua_State *pL,const char *key)
{
	int result;
	lua_getfield(pL,-1,key);
	result=(int)lua_tonumber(pL,-1);
	lua_pop(pL,1);
	return result;
}

//读取lua表中的字符串
int getfieldstr(lua_State *pL,const char *key,char *str)
{
 
	const char *tmp;
	lua_getfield(pL,-1,key);
	tmp=(const char *)lua_tostring(pL,-1);
	strcpy(str,tmp); 
	lua_pop(pL,1);
	return 0;
}




//以下为几个通用函数



// 调试函数
// 输出到调试器
int JY_Debug(const char * fmt,...)
{
    if (!IsDebug) return 0;
    char message[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);
    diagnosticsLog("DEBUG", message);
    svcOutputDebugString(message, strlen(message));
    return 0;
}
// 调试函数
// 输出到标准错误流
int JY_Error(const char * fmt,...)
{
    time_t t;
    struct tm *newtime;
 
    va_list argptr;
    char string[1024];
       
	va_start(argptr, fmt);
	vsnprintf(string, sizeof(string), fmt, argptr);
	va_end(argptr);
    
	time(&t);
    diagnosticsLog("ERROR", string);
    newtime=localtime(&t);
	fprintf(stderr,"%02d:%02d:%02d %s\n",newtime->tm_hour,newtime->tm_min,newtime->tm_sec,string);
 	fflush(stderr);
	return 0;
} 


 

// 限制x大小
int limitX(int x, int xmin, int xmax)
{
    if(x>xmax)
		x=xmax;
	if(x<xmin)
		x=xmin;
	return x;
}



// 返回文件长度，若为0，则文件可能不存在
int FileLength(const char *filename)
{
    FILE   *f;  
    int ll;
    if((f=fopen(filename,"rb"))==NULL){
        return 0;            // 文件不存在，返回
	}
    fseek(f,0,SEEK_END);  
    ll=ftell(f);    //这里得到的len就是文件的长度了
    fclose(f);   
	return ll;
}



