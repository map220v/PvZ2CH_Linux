#include <stdio.h>
#include <string.h>
#include <cstdint>
#include <cstdarg>

#include "../../linker/dlfcn.h"
#include "../And64InlineHook/And64InlineHook.hpp"

int fb_width = 1600, fb_height = 1200;

uintptr_t *gMessageRouter = NULL;
uintptr_t *Message_SyncPlayerInfoFinish = NULL;

void (*_Sexy_OutputDebugStr)(char const* log, ...);
void Sexy_OutputDebugStr(char const* log, ...)
{
	va_list args;
	va_start(args, log);
	if(strncmp(log, "LevelUtils::readLevelMetaData", 29) &&
	   strncmp(log, "creating render list", 20) &&
	   strncmp(log, "start sort", 10) &&
	   strncmp(log, "resetting render list", 21) &&
	   strncmp(log, "end sort, start draw", 20) &&
	   strncmp(log, "end draw", 8)
	) {
		printf("[SexyDebug] ");
		vprintf(log, args);
		printf("\n");
	}
	va_end(args);
}

void (*_MessageBroadcastBool)(void *, void *, bool);

int64_t (*_TryCheckAccount)(void);
int64_t TryCheckAccount(void)
{
    _MessageBroadcastBool((void *)*gMessageRouter, (void *)Message_SyncPlayerInfoFinish, true);

    return 0;
}

int64_t (*_OnStarConverted)(void *self, bool success);
int64_t OnStarConverted(void *self, bool success) {
    return _OnStarConverted(self, true);
}

bool (*_PlayerHasCompletedTutorial)(void *self, int id);
bool PlayerHasCompletedTutorial(void *self, int id)
{
    if (id == 20 || id == 23 || id == 24 || id == 30 ||
		id == 39 || id == 41 || id == 69
	) {
		return true;
	}
	return _PlayerHasCompletedTutorial(self, id);
}

bool (*_IsUnlockRechargeNode)(void *self, int id);
bool IsUnlockRechargeNode(void *self, int id)
{
	if (id == 20) {
		return true;
	}
	return _IsUnlockRechargeNode(self, id);
}

void (*_GetScreenSizeInPixels)(void *appDriver, int *width, int *height);
void GetScreenSizeInPixels(void *appDriver, int *width, int *height)
{
	*width = fb_width;
	*height = fb_height;
}

void (*_GetScreenSizeInPoints)(int *width, int *height);
void GetScreenSizeInPoints(int *width, int *height)
{
	*width = fb_width;
	*height = fb_height;
}

int64_t RetZero()
{
    return 0;
}

extern "C" {

void set_game_resolution(int width, int height)
{
	fb_width = width;
	fb_height = height;
}

void init_pvz2_hooks(void *handle)
{
	gMessageRouter = (decltype(gMessageRouter))bionic_dlsym(handle, "gMessageRouter");
	Message_SyncPlayerInfoFinish = (decltype(Message_SyncPlayerInfoFinish))bionic_dlsym(handle, "_ZN7Message20SyncPlayerInfoFinishEb");
	_MessageBroadcastBool = (decltype(_MessageBroadcastBool))bionic_dlsym(handle, "_ZN13MessageRouter9BroadcastIbbEEvPFvT_ET0_");

    A64HookFunction(bionic_dlsym(handle, "_ZN7LawnApp19IsForbiddenPlatformEv"),
		(void *)RetZero, NULL);
	A64HookFunction(bionic_dlsym(handle, "_ZN16AccountRemoveMgr15TryCheckAccountEb"),
		(void *)TryCheckAccount, (void **)&_TryCheckAccount);

	A64HookFunction(bionic_dlsym(handle, "_ZN4Sexy15OutputDebugStrFEPKcz"),
		(void *)Sexy_OutputDebugStr, (void **)&_Sexy_OutputDebugStr);

    //androidNetworkMsgProcess::SendHttpRequest block
    A64HookFunction(bionic_dlsym(handle, "_ZN24androidNetworkMsgProcess15SendHttpRequestERSt3mapISsSsSt4lessISsESaISt4pairIKSsSsEEEbRS4_bb"),
		(void *)RetZero, NULL);
    //Star convert Plants Level no network fix
    A64HookFunction(bionic_dlsym(handle, "_ZN17StarConvertObject15OnStarConvertedEb"),
		(void *)OnStarConverted, (void **)&_OnStarConverted);
    //Disable broken tutorials
    A64HookFunction(bionic_dlsym(handle, "_ZNK10PlayerInfo26PlayerHasCompletedTutorialE16MapTutorialState"),
		(void *)PlayerHasCompletedTutorial, (void **)&_PlayerHasCompletedTutorial);

	//Enable Turbo Button
    A64HookFunction(bionic_dlsym(handle, "_ZN10PlayerInfo20IsUnlockRechargeNodeE12RechargeNode"),
		(void *)IsUnlockRechargeNode, (void **)&_IsUnlockRechargeNode);

#pragma region LUA_DISABLE
#if 1
	//Sexy::LazySingleton<Lua::CLuaEngine>::GetInstancePtr
    A64HookFunction(bionic_dlsym(handle, "_ZN4Sexy13LazySingletonIN3Lua10CLuaEngineEE14GetInstancePtrEv"),
		(void *)RetZero, NULL);
    //LuaUpdateMgr::Init
    A64HookFunction(bionic_dlsym(handle, "_ZN12LuaUpdateMgr4InitEv"),
		(void *)RetZero, NULL);
    //Lua::CLuaEngine::ExecuteTableFunction called by UIWidget::ResetUI
    A64HookFunction(bionic_dlsym(handle, "_ZN3Lua10CLuaEngine20ExecuteTableFunctionEPKcS2_"),
		(void *)RetZero, NULL);
    //Lua::CLuaEngine::OnNetworkMsg called by INetworkMsgProcess::ProcessMsg
    A64HookFunction(bionic_dlsym(handle, "_ZN3Lua10CLuaEngine12OnNetworkMsgESsR11_NetWorkMsg"),
		(void *)RetZero, NULL);
    //LawnApp::ShowPlantFamilyUI LUA based, so just remove.
    A64HookFunction(bionic_dlsym(handle, "_ZN7LawnApp17ShowPlantFamilyUIEi"),
		(void *)RetZero, NULL);
#endif
#pragma endregion

#pragma region JVM_WA
	//Workaround for missing jvm object cleanups by replacing jvm calls with native hooks
    A64HookFunction(bionic_dlsym(handle, "_ZN7Android8Graphics21GetScreenSizeInPixelsEPN4Sexy16AndroidAppDriverEPiS4_"),
		(void *)GetScreenSizeInPixels, (void **)_GetScreenSizeInPixels);
    A64HookFunction(bionic_dlsym(handle, "_ZN7Android8Graphics21GetScreenSizeInPointsEPiS1_"),
		(void *)GetScreenSizeInPoints, (void **)_GetScreenSizeInPoints);
	//Skip function call to fix crash on exit. This function only gets called on exit.
    A64HookFunction(bionic_dlsym(handle, "_ZN7_JNIEnv15DeleteGlobalRefEP8_jobject"),
		(void *)RetZero, NULL);
#pragma endregion

}

}
