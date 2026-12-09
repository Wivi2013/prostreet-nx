/******************************************************************************
 * The MIT License (MIT)
 * 
 * Copyright (c) 2015-2016 Baldur Karlsson
 * 
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 * 
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 * 
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 ******************************************************************************/

#pragma once

#if !defined(RENDERDOC_NO_STDINT)
#include <stdint.h>
#endif

#if defined(WIN32) || defined(_WIN32)
	#define RENDERDOC_CC __cdecl
#elif defined(__linux__)
	#define RENDERDOC_CC
#else
	#error "Unknown platform"
#endif

#ifdef __cplusplus
extern "C" {
#endif
	
 



typedef enum
{
	 





	eRENDERDOC_Option_AllowVSync = 0,
	
	 





	eRENDERDOC_Option_AllowFullscreen = 1,

	 






	eRENDERDOC_Option_DebugDeviceMode = 2,
	
	 





	eRENDERDOC_Option_CaptureCallstacks = 3,
	
	 







	eRENDERDOC_Option_CaptureCallstacksOnlyDraws = 4,

	 






	eRENDERDOC_Option_DelayForDebugger = 5,
	
	 







	eRENDERDOC_Option_VerifyMapWrites = 6,
	
	 






	eRENDERDOC_Option_HookIntoChildren = 7,

	 







	eRENDERDOC_Option_RefAllResources = 8,

	 









	eRENDERDOC_Option_SaveAllInitials = 9,

	 













	eRENDERDOC_Option_CaptureAllCmdLists = 10,

	 





	eRENDERDOC_Option_DebugOutputMute = 11,

} RENDERDOC_CaptureOption;

 



typedef int (RENDERDOC_CC *pRENDERDOC_SetCaptureOptionU32)(RENDERDOC_CaptureOption opt, uint32_t val);
typedef int (RENDERDOC_CC *pRENDERDOC_SetCaptureOptionF32)(RENDERDOC_CaptureOption opt, float val);

 


typedef uint32_t (RENDERDOC_CC *pRENDERDOC_GetCaptureOptionU32)(RENDERDOC_CaptureOption opt);

 


typedef float (RENDERDOC_CC *pRENDERDOC_GetCaptureOptionF32)(RENDERDOC_CaptureOption opt);

typedef enum
{
	 
	eRENDERDOC_Key_0 = 0x30,
	eRENDERDOC_Key_1 = 0x31,
	eRENDERDOC_Key_2 = 0x32,
	eRENDERDOC_Key_3 = 0x33,
	eRENDERDOC_Key_4 = 0x34,
	eRENDERDOC_Key_5 = 0x35,
	eRENDERDOC_Key_6 = 0x36,
	eRENDERDOC_Key_7 = 0x37,
	eRENDERDOC_Key_8 = 0x38,
	eRENDERDOC_Key_9 = 0x39,

	 
	eRENDERDOC_Key_A = 0x41,
	eRENDERDOC_Key_B = 0x42,
	eRENDERDOC_Key_C = 0x43,
	eRENDERDOC_Key_D = 0x44,
	eRENDERDOC_Key_E = 0x45,
	eRENDERDOC_Key_F = 0x46,
	eRENDERDOC_Key_G = 0x47,
	eRENDERDOC_Key_H = 0x48,
	eRENDERDOC_Key_I = 0x49,
	eRENDERDOC_Key_J = 0x4A,
	eRENDERDOC_Key_K = 0x4B,
	eRENDERDOC_Key_L = 0x4C,
	eRENDERDOC_Key_M = 0x4D,
	eRENDERDOC_Key_N = 0x4E,
	eRENDERDOC_Key_O = 0x4F,
	eRENDERDOC_Key_P = 0x50,
	eRENDERDOC_Key_Q = 0x51,
	eRENDERDOC_Key_R = 0x52,
	eRENDERDOC_Key_S = 0x53,
	eRENDERDOC_Key_T = 0x54,
	eRENDERDOC_Key_U = 0x55,
	eRENDERDOC_Key_V = 0x56,
	eRENDERDOC_Key_W = 0x57,
	eRENDERDOC_Key_X = 0x58,
	eRENDERDOC_Key_Y = 0x59,
	eRENDERDOC_Key_Z = 0x5A,

	 

	eRENDERDOC_Key_NonPrintable = 0x100,

	eRENDERDOC_Key_Divide,
	eRENDERDOC_Key_Multiply,
	eRENDERDOC_Key_Subtract,
	eRENDERDOC_Key_Plus,

	eRENDERDOC_Key_F1,
	eRENDERDOC_Key_F2,
	eRENDERDOC_Key_F3,
	eRENDERDOC_Key_F4,
	eRENDERDOC_Key_F5,
	eRENDERDOC_Key_F6,
	eRENDERDOC_Key_F7,
	eRENDERDOC_Key_F8,
	eRENDERDOC_Key_F9,
	eRENDERDOC_Key_F10,
	eRENDERDOC_Key_F11,
	eRENDERDOC_Key_F12,

	eRENDERDOC_Key_Home,
	eRENDERDOC_Key_End,
	eRENDERDOC_Key_Insert,
	eRENDERDOC_Key_Delete,
	eRENDERDOC_Key_PageUp,
	eRENDERDOC_Key_PageDn,

	eRENDERDOC_Key_Backspace,
	eRENDERDOC_Key_Tab,
	eRENDERDOC_Key_PrtScrn,
	eRENDERDOC_Key_Pause,

	eRENDERDOC_Key_Max,
} RENDERDOC_InputButton;

 


typedef void (RENDERDOC_CC *pRENDERDOC_SetFocusToggleKeys)(RENDERDOC_InputButton *keys, int num);

 


typedef void (RENDERDOC_CC *pRENDERDOC_SetCaptureKeys)(RENDERDOC_InputButton *keys, int num);

typedef enum
{
	 
	eRENDERDOC_Overlay_Enabled = 0x1,

	 
	eRENDERDOC_Overlay_FrameRate = 0x2,

	 
	eRENDERDOC_Overlay_FrameNumber = 0x4,

	 
	eRENDERDOC_Overlay_CaptureList = 0x8,

	 
	eRENDERDOC_Overlay_Default =
	       (eRENDERDOC_Overlay_Enabled|
	        eRENDERDOC_Overlay_FrameRate|
	        eRENDERDOC_Overlay_FrameNumber|
	        eRENDERDOC_Overlay_CaptureList),

	 
	eRENDERDOC_Overlay_All = ~0U,

	 
	eRENDERDOC_Overlay_None = 0,
} RENDERDOC_OverlayBits;

 
typedef uint32_t (RENDERDOC_CC *pRENDERDOC_GetOverlayBits)();
 
typedef void (RENDERDOC_CC *pRENDERDOC_MaskOverlayBits)(uint32_t And, uint32_t Or);

 





typedef void (RENDERDOC_CC *pRENDERDOC_Shutdown)();

 




typedef void (RENDERDOC_CC *pRENDERDOC_UnloadCrashHandler)();

 
















typedef void (RENDERDOC_CC *pRENDERDOC_SetLogFilePathTemplate)(const char *pathtemplate);

 
typedef const char* (RENDERDOC_CC *pRENDERDOC_GetLogFilePathTemplate)();

 
typedef uint32_t (RENDERDOC_CC *pRENDERDOC_GetNumCaptures)();

 













typedef uint32_t (RENDERDOC_CC *pRENDERDOC_GetCapture)(uint32_t idx, char *logfile, uint32_t *pathlength, uint64_t *timestamp);

 
typedef void (RENDERDOC_CC *pRENDERDOC_TriggerCapture)();

 
typedef uint32_t (RENDERDOC_CC *pRENDERDOC_IsRemoteAccessConnected)();

 








typedef uint32_t (RENDERDOC_CC *pRENDERDOC_LaunchReplayUI)(uint32_t connectRemoteAccess, const char *cmdline);

 


typedef void (RENDERDOC_CC *pRENDERDOC_GetAPIVersion)(int *major, int *minor, int *patch);

 



 


typedef void* RENDERDOC_DevicePointer;

 


typedef void* RENDERDOC_WindowHandle;

 

typedef void (RENDERDOC_CC *pRENDERDOC_SetActiveWindow)(RENDERDOC_DevicePointer device, RENDERDOC_WindowHandle wndHandle);

 










 






typedef void (RENDERDOC_CC *pRENDERDOC_StartFrameCapture)(RENDERDOC_DevicePointer device, RENDERDOC_WindowHandle wndHandle);

 


typedef uint32_t (RENDERDOC_CC *pRENDERDOC_IsFrameCapturing)();

 


typedef uint32_t (RENDERDOC_CC *pRENDERDOC_EndFrameCapture)(RENDERDOC_DevicePointer device, RENDERDOC_WindowHandle wndHandle);

 



 








typedef enum
{
	eRENDERDOC_API_Version_1_0_0 = 10000,  
	eRENDERDOC_API_Version_1_0_1 = 10001,  
} RENDERDOC_Version;

 





 
typedef struct
{
	pRENDERDOC_GetAPIVersion              GetAPIVersion;

	pRENDERDOC_SetCaptureOptionU32        SetCaptureOptionU32;
	pRENDERDOC_SetCaptureOptionF32        SetCaptureOptionF32;

	pRENDERDOC_GetCaptureOptionU32        GetCaptureOptionU32;
	pRENDERDOC_GetCaptureOptionF32        GetCaptureOptionF32;

	pRENDERDOC_SetFocusToggleKeys         SetFocusToggleKeys;
	pRENDERDOC_SetCaptureKeys             SetCaptureKeys;

	pRENDERDOC_GetOverlayBits             GetOverlayBits;
	pRENDERDOC_MaskOverlayBits            MaskOverlayBits;

	pRENDERDOC_Shutdown                   Shutdown;
	pRENDERDOC_UnloadCrashHandler         UnloadCrashHandler;

	pRENDERDOC_SetLogFilePathTemplate     SetLogFilePathTemplate;
	pRENDERDOC_GetLogFilePathTemplate     GetLogFilePathTemplate;

	pRENDERDOC_GetNumCaptures             GetNumCaptures;
	pRENDERDOC_GetCapture                 GetCapture;

	pRENDERDOC_TriggerCapture             TriggerCapture;

	pRENDERDOC_IsRemoteAccessConnected    IsRemoteAccessConnected;
	pRENDERDOC_LaunchReplayUI             LaunchReplayUI;

	pRENDERDOC_SetActiveWindow            SetActiveWindow;

	pRENDERDOC_StartFrameCapture          StartFrameCapture;
	pRENDERDOC_IsFrameCapturing           IsFrameCapturing;
	pRENDERDOC_EndFrameCapture            EndFrameCapture;
} RENDERDOC_API_1_0_1;

typedef RENDERDOC_API_1_0_1 RENDERDOC_API_1_0_0;

 





















typedef int (RENDERDOC_CC *pRENDERDOC_GetAPI)(RENDERDOC_Version version, void **outAPIPointers);

#ifdef __cplusplus
}   
#endif
