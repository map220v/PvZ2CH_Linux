#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <libgen.h>
#include <linux/limits.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

#include "jvm/jni.h"

static jobject pm_info;
static jobjectArray pm_signatures;

jfloat scale_factor = 0.5f;

#define EVENT_TOUCH       0
#define EVENT_KEY         1
#define EVENT_LONGPRESS   2
#define EVENT_PINCH       3
#define EVENT_FLICK       4
#define EVENT_BACK_BUTTON 5

#define PADDING           0xDEADBEEF

typedef struct TouchEventData {
	int ident;
	int x, y;
	int prevX, prevY;
	double timestamp;
	int phase; // 0=BEGAN, 1=MOVED, 2=STATIONARY, 3=ENDED, 4=CANCELLED
} TouchEventData;

typedef struct KeyEventData {
	int keyCode;
	int unicodeChar;
	int keyEvent; // 0=ACTION_DOWN, 1=ACTION_UP
	double timestamp;
	int repeatCount;
} KeyEventData;

typedef struct LongPressEventData {
	int x, y;
} LongPressEventData;

typedef struct PinchEventData {
	int x, y;
	float scaleDistSq;
	float scaleDelta;
} PinchEventData;

typedef struct FlickEventData {
	int x, y;
	double velocityX;
	double velocityY;
} FlickEventData;

typedef struct UIEventNode {
	struct UIEventNode *next;
	unsigned char type;
	union {
		TouchEventData touch;
		KeyEventData key;
		LongPressEventData longPress;
		PinchEventData pinch;
		FlickEventData flick;
		// back button needs no extra data
	} data;
} UIEventNode;

static UIEventNode *event_queue_head = NULL;
static UIEventNode *event_queue_tail = NULL;

void enqueue_touch_event(int ident, int x, int y, int prevX, int prevY,
						 double timestamp, int phase)
{
	UIEventNode *node = calloc(1, sizeof(UIEventNode));
	if (!node) return;
	node->type = EVENT_TOUCH;
	node->data.touch.ident = ident;
	node->data.touch.x = x;
	node->data.touch.y = y;
	node->data.touch.prevX = prevX;
	node->data.touch.prevY = prevY;
	node->data.touch.timestamp = timestamp;
	node->data.touch.phase = phase;
	if (event_queue_tail) {
		event_queue_tail->next = node;
		event_queue_tail = node;
	} else {
		event_queue_head = event_queue_tail = node;
	}
}

void enqueue_key_event(int keyCode, int unicodeChar, int keyEvent,
					   double timestamp, int repeatCount)
{
	UIEventNode *node = calloc(1, sizeof(UIEventNode));
	if (!node) return;
	node->type = EVENT_KEY;
	node->data.key.keyCode = keyCode;
	node->data.key.unicodeChar = unicodeChar;
	node->data.key.keyEvent = keyEvent;
	node->data.key.timestamp = timestamp;
	node->data.key.repeatCount = repeatCount;
	if (event_queue_tail) {
		event_queue_tail->next = node;
		event_queue_tail = node;
	} else {
		event_queue_head = event_queue_tail = node;
	}
}

void enqueue_longpress_event(int x, int y)
{
	UIEventNode *node = calloc(1, sizeof(UIEventNode));
	if (!node) return;
	node->type = EVENT_LONGPRESS;
	node->data.longPress.x = x;
	node->data.longPress.y = y;
	if (event_queue_tail) {
		event_queue_tail->next = node;
		event_queue_tail = node;
	} else {
		event_queue_head = event_queue_tail = node;
	}
}

void enqueue_pinch_event(int x, int y, float scaleDistSq, float scaleDelta)
{
	UIEventNode *node = calloc(1, sizeof(UIEventNode));
	if (!node) return;
	node->type = EVENT_PINCH;
	node->data.pinch.x = x;
	node->data.pinch.y = y;
	node->data.pinch.scaleDistSq = scaleDistSq;
	node->data.pinch.scaleDelta = scaleDelta;
	if (event_queue_tail) {
		event_queue_tail->next = node;
		event_queue_tail = node;
	} else {
		event_queue_head = event_queue_tail = node;
	}
}

void enqueue_flick_event(int x, int y, double velocityX, double velocityY)
{
	UIEventNode *node = calloc(1, sizeof(UIEventNode));
	if (!node) return;
	node->type = EVENT_FLICK;
	node->data.flick.x = x;
	node->data.flick.y = y;
	node->data.flick.velocityX = velocityX;
	node->data.flick.velocityY = velocityY;
	if (event_queue_tail) {
		event_queue_tail->next = node;
		event_queue_tail = node;
	} else {
		event_queue_head = event_queue_tail = node;
	}
}

void enqueue_back_button_event(void)
{
	UIEventNode *node = calloc(1, sizeof(UIEventNode));
	if (!node) return;
	node->type = EVENT_BACK_BUTTON;
	if (event_queue_tail) {
		event_queue_tail->next = node;
		event_queue_tail = node;
	} else {
		event_queue_head = event_queue_tail = node;
	}
}

static inline void write_int(unsigned char **ptr, int val)
{
	*(int*)(*ptr) = val;
	*ptr += sizeof(int);
}

static inline void write_float(unsigned char **ptr, float val)
{
	*(float*)(*ptr) = val;
	*ptr += sizeof(float);
}

static inline void write_double(unsigned char **ptr, double val)
{
	*(double*)(*ptr) = val;
	*ptr += sizeof(double);
}

jboolean com_popcap_SexyAppFramework_AndroidGameApp_UI_ProcessEvents(JNIEnv *env, jobject object, va_list args)
{
	jobject direct_buffer = va_arg(args, jobject);
	if (direct_buffer == 0)
		return 0;
	void *data = (*env)->GetDirectBufferAddress(env, direct_buffer);
	jlong capacity = (*env)->GetDirectBufferCapacity(env, direct_buffer);

	unsigned char *ptr = (unsigned char *)data + 16;
	size_t max_size = (size_t)capacity - 16;
	int event_count = 0;
	jboolean more_events = JNI_FALSE;

	while (event_queue_head && max_size > 0) {
		UIEventNode *node = event_queue_head;
		size_t needed = sizeof(int);

		switch (node->type) {
			case EVENT_TOUCH:
				needed += 6 * sizeof(int) + sizeof(double) + 3 * sizeof(int);
				break;
			case EVENT_KEY:
				needed += 3 * sizeof(int) + sizeof(double) + 2 * sizeof(int);
				break;
			case EVENT_LONGPRESS:
				needed += 3 * sizeof(int);
				break;
			case EVENT_PINCH:
				needed += 2 * sizeof(int) + 2 * sizeof(float) + 3 * sizeof(int);
				break;
			case EVENT_FLICK:
				needed += 2 * sizeof(int) + 2 * sizeof(double) + sizeof(int);
				break;
			case EVENT_BACK_BUTTON:
				needed += 3 * sizeof(int);
				break;
			default:
				event_queue_head = node->next;
				if (!event_queue_head) event_queue_tail = NULL;
				free(node);
				continue;
		}

		if (needed > max_size) {
			more_events = JNI_TRUE;
			break;
		}

		//serialize
		write_int(&ptr, node->type);
		switch (node->type) {
			case EVENT_TOUCH: {
				TouchEventData *d = &node->data.touch;
				write_int(&ptr, d->ident);
				write_int(&ptr, d->x);
				write_int(&ptr, d->y);
				write_int(&ptr, d->prevX);
				write_int(&ptr, d->prevY);
				write_int(&ptr, 1); //tap count
				write_double(&ptr, d->timestamp);
				write_int(&ptr, d->phase);
				write_int(&ptr, PADDING);
				write_int(&ptr, PADDING);
				break;
			}
			case EVENT_KEY: {
				KeyEventData *d = &node->data.key;
				write_int(&ptr, d->keyCode);
				write_int(&ptr, d->unicodeChar);
				write_int(&ptr, d->keyEvent);
				write_double(&ptr, d->timestamp);
				write_int(&ptr, d->repeatCount);
				write_int(&ptr, PADDING);
				break;
			}
			case EVENT_LONGPRESS: {
				LongPressEventData *d = &node->data.longPress;
				write_int(&ptr, d->x);
				write_int(&ptr, d->y);
				write_int(&ptr, PADDING);
				break;
			}
			case EVENT_PINCH: {
				PinchEventData *d = &node->data.pinch;
				write_int(&ptr, d->x);
				write_int(&ptr, d->y);
				write_float(&ptr, d->scaleDistSq);
				write_float(&ptr, d->scaleDelta);
				write_int(&ptr, PADDING);
				write_int(&ptr, PADDING);
				write_int(&ptr, PADDING);
				break;
			}
			case EVENT_FLICK: {
				FlickEventData *d = &node->data.flick;
				write_int(&ptr, d->x);
				write_int(&ptr, d->y);
				write_double(&ptr, d->velocityX);
				write_double(&ptr, d->velocityY);
				write_int(&ptr, PADDING);
				break;
			}
			case EVENT_BACK_BUTTON: {
				write_int(&ptr, PADDING);
				write_int(&ptr, PADDING);
				write_int(&ptr, PADDING);
				break;
			}
			default:
				break;
		}

		event_queue_head = node->next;
		if (!event_queue_head) event_queue_tail = NULL;
		free(node);

		event_count++;
		max_size -= needed;
	}

	*(int*)data = event_count;

	return more_events;
}

void com_popcap_SexyAppFramework_AndroidGameApp_UI_StartShowProgressbar(JNIEnv *env, jobject object, va_list args)
{
	return;
}

void com_popcap_SexyAppFramework_AndroidGameApp_UI_FinishShowProgressBar(JNIEnv *env, jobject object, va_list args)
{
	return;
}

void com_popcap_SexyAppFramework_AndroidGameApp_UI_DidRecieveFocus(JNIEnv *env, jobject object, va_list args)
{
	return;
}

void com_popcap_SexyAppFramework_AndroidGameApp_UI_ShowAlertDialog(JNIEnv *env, jobject object, va_list args)
{
	const char *title = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	const char *msg = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	//const char *ok = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	printf("[AlertDialog] Title=\"%s\" Msg=\"%s\"\n", title, msg);
}

void com_popcap_SexyAppFramework_AndroidGameApp_Util_NotifyDecompressStage(JNIEnv *env, jobject object, va_list args)
{
	return;
}

void com_popcap_SexyAppFramework_AndroidGameApp_Util_OpenSystemSetting(JNIEnv *env, jobject object, va_list args)
{
	return;
}

void com_popcap_SexyAppFramework_AndroidAchievementDriverManager_Initialize(JNIEnv *env, jobject object, va_list args)
{
	return;
}

void com_popcap_SexyAppFramework_AndroidShareDriverManager_Initialize(JNIEnv *env, jobject object, va_list args)
{
	return;
}

jobject android_content_pm_PackageManager_getPackageInfo(JNIEnv *env, jobject object, va_list args)
{
	//const char *package_name = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	//jint flags = va_arg(args, jint);
	if (!pm_info) {
		pm_info = (*env)->AllocObject(env, (*env)->FindClass(env, "android/content/pm/PackageInfo"));
	}
	return pm_info;
}

jobjectArray android_content_pm_PackageInfo_signatures(JNIEnv *env, jobject object, va_list args)
{
	if (!pm_signatures) {
		jobject signature = (*env)->AllocObject(env, (*env)->FindClass(env, "android/content/pm/Signature"));
		pm_signatures = (*env)->NewObjectArray(env, 1, (*env)->FindClass(env, "android/content/pm/Signature"), NULL);
		(*env)->SetObjectArrayElement(env, pm_signatures, 0, signature);
	}
	return pm_signatures;
}

jint android_content_pm_Signature_hashCode(JNIEnv *env, jobject object, va_list args)
{
	return 0xCC6ECB51;
}

jint com_popcap_SexyAppFramework_AndroidHttpProxy_GetNetworkStatus(JNIEnv *env, jobject object, va_list args)
{
	return 0; //No Network
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetUserDataFolder(JNIEnv *env, jobject object, va_list args)
{
	char path[PATH_MAX];
	char final_path[PATH_MAX];

	ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1);
	path[len] = '\0';

	char *dir = dirname(path);
	snprintf(final_path, sizeof(final_path), "%s/userdata/", dir);

	return (*env)->NewStringUTF(env, final_path);
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetCacheDataFolder(JNIEnv *env, jobject object, va_list args)
{
	return com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetUserDataFolder(env, object, args);
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetAppSupportDataFolder(JNIEnv *env, jobject object, va_list args)
{
	return com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetUserDataFolder(env, object, args);
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetExternalFilesDirectory(JNIEnv *env, jobject object, va_list args)
{
	return com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetUserDataFolder(env, object, args);
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetExternalStorageDirectory(JNIEnv *env, jobject object, va_list args)
{
	return 0; //SDCard Dir
}

jlong com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetFileSystemBlockCount(JNIEnv *env, jobject object, va_list args)
{
	const char *filename = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);

	struct statvfs stat;
	if (statvfs(filename, &stat) != 0) {
		return -1L;
	}

	return stat.f_blocks;
}

jlong com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetFileSystemBlocksFree(JNIEnv *env, jobject object, va_list args)
{
	const char *filename = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);

	struct statvfs stat;
	if (statvfs(filename, &stat) != 0) {
		return -1L;
	}

	return stat.f_bavail;
}

jlong com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetFileSystemBlockSize(JNIEnv *env, jobject object, va_list args)
{
	const char *filename = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);

	struct statvfs stat;
	if (statvfs(filename, &stat) != 0) {
		return -1L;
	}

	return stat.f_bsize;
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Info_SysGetProductVersion(JNIEnv *env, jobject object, va_list args)
{
	return (*env)->NewStringUTF(env, "1.0.0");
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Info_SysGetProductVersionString(JNIEnv *env, jobject object, va_list args)
{
	return (*env)->NewStringUTF(env, "1.0.0");
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Util_GetPackageName(JNIEnv *env, jobject object, va_list args)
{
	return (*env)->NewStringUTF(env, "com.popcap.pvz2cthddev");
}

jlong com_popcap_SexyAppFramework_AndroidGameApp_Util_GetElapsedRealtime(JNIEnv *env, jobject object, va_list args)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_BOOTTIME, &ts) == 0) {
		return ts.tv_sec;
	}
	return 0;
}

jboolean com_popcap_SexyAppFramework_AndroidGameApp_Config_ConfigKeyExists(JNIEnv *env, jobject object, va_list args)
{
	//const char *key = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	//placeholder
	return JNI_FALSE;
}

jboolean com_popcap_SexyAppFramework_AndroidGameApp_Config_ConfigWriteInteger(JNIEnv *env, jobject object, va_list args)
{
	//const char *key = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	//jint value = va_arg(args, jint);
	//placeholder
	return JNI_FALSE;
}

jboolean com_popcap_SexyAppFramework_AndroidGameApp_Config_ConfigWriteString(JNIEnv *env, jobject object, va_list args)
{
	//const char *key = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	//const char *value = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	//placeholder
	return JNI_FALSE;
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Config_ConfigReadString(JNIEnv *env, jobject object, va_list args)
{
	//const char *key = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	//placeholder
	return 0;
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Config_ConfigReadStringEx(JNIEnv *env, jobject object, va_list args)
{
	return com_popcap_SexyAppFramework_AndroidGameApp_Config_ConfigReadString(env, object, args);
}

jlong com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetAssetFileSize(JNIEnv *env, jobject object, va_list args)
{
	const char *prefix = "ASSET:";
	size_t prefix_len = strlen(prefix);
	const char *filename = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);

	printf("SexyApp checks %s asset size\n", filename);

	if (strncmp(filename, prefix, prefix_len) != 0) {
		return -1L;
	}

	char path[PATH_MAX];
	ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1);
	path[len] = '\0';

	char *dir = dirname(path);
	const char *relative_part = filename + prefix_len;

	char final_path[PATH_MAX];
	snprintf(final_path, sizeof(final_path), "%s/assets/%s.smf", dir, relative_part);

	struct stat st;
	if (stat(final_path, &st) != 0) {
		return -1L;
	}

	return st.st_size;
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Resources_GetAssetFileInfo(JNIEnv *env, jobject object, va_list args)
{
	const char *prefix = "ASSET:";
	size_t prefix_len = strlen(prefix);
	const char *filename = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	jlong *fileinfo = (*env)->GetLongArrayElements(env, va_arg(args, jlongArray), NULL);

	printf("SexyApp checks %s asset info\n", filename);

	if (strncmp(filename, prefix, prefix_len) != 0) {
		struct stat st;
		if (stat(filename, &st) != 0) {
			return 0;
		}

		fileinfo[0] = 0; //offset
		fileinfo[1] = st.st_size; //size

		return (*env)->NewStringUTF(env, filename);
	}

	char path[PATH_MAX];
	ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1);
	path[len] = '\0';

	char *dir = dirname(path);
	const char *relative_part = filename + prefix_len;

	char final_path[PATH_MAX];
	snprintf(final_path, sizeof(final_path), "%s/assets/%s.smf", dir, relative_part);

	struct stat st;
	if (stat(final_path, &st) != 0) {
		return 0;
	}

	fileinfo[0] = 0; //offset
	fileinfo[1] = st.st_size; //size

	return (*env)->NewStringUTF(env, final_path);
}

jlong com_popcap_SexyAppFramework_AndroidSurfaceView_Graphics_GetGLViewSysFBO(JNIEnv *env, jobject object, va_list args)
{
	return -1L;
}

void com_popcap_SexyAppFramework_AndroidSurfaceView_Graphics_GetScreenSizeInPixels(JNIEnv *env, jobject object, va_list args)
{
	jint *resolution = (*env)->GetIntArrayElements(env, va_arg(args, jintArray), NULL);
	//placeholder&unused(implemented using hooks)
	resolution[0] = 1600;
	resolution[1] = 1200;
}

void com_popcap_SexyAppFramework_AndroidSurfaceView_Graphics_GetScreenSizeInPoints(JNIEnv *env, jobject object, va_list args)
{
	jint *resolution = (*env)->GetIntArrayElements(env, va_arg(args, jintArray), NULL);
	//placeholder&unused(implemented using hooks)
	resolution[0] = 1600;
	resolution[1] = 1200;
}

jboolean com_popcap_SexyAppFramework_AndroidSurfaceView_Graphics_IsOpenGLES20(JNIEnv *env, jobject object, va_list args)
{
	return JNI_TRUE;
}

jfloat com_popcap_SexyAppFramework_AndroidSurfaceView_Graphics_GetGLViewScaleFactor(JNIEnv *env, jobject object, va_list args)
{
	return scale_factor;
}

void com_popcap_SexyAppFramework_AndroidSurfaceView_Graphics_SetGLViewScaleFactor(JNIEnv *env, jobject object, va_list args)
{
	scale_factor = va_arg(args, jdouble);
}

jboolean com_popcap_SexyAppFramework_AndroidSurfaceView_Graphics_CanSetGLViewScaleFactor(JNIEnv *env, jobject object, va_list args)
{
	return JNI_TRUE;
}

jint com_popcap_SexyAppFramework_AndroidGameApp_Device_GetCurrentUIOrientation(JNIEnv *env, jobject object, va_list args)
{
	return 4;
}

void com_popcap_SexyAppFramework_AndroidGameApp_Device_CopyToClipBoard(JNIEnv *env, jobject object, va_list args)
{
	//const char *content = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	return;
}

void com_popcap_SexyAppFramework_AndroidGameApp_Device_ExitApp(JNIEnv *env, jobject object, va_list args)
{
	return;
}

void com_popcap_SexyAppFramework_AndroidGameApp_Util_StartPNS(JNIEnv *env, jobject object, va_list args)
{
	return;
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Util_GetUUIDString(JNIEnv *env, jobject object, va_list args)
{
	//return (*env)->NewStringUTF(env, "72aaba2d-7da1-4a84-b0e2-926db4371f6a");
	return (*env)->NewStringUTF(env, "00000000-0000-0000-0000-000000000000");
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Diag_GetUniqueCharacterID(JNIEnv *env, jobject object, va_list args)
{
	return (*env)->NewStringUTF(env, "1234");
}

jint com_popcap_SexyAppFramework_AndroidGameApp_Diag_GetMobileCardType(JNIEnv *env, jobject object, va_list args)
{
	return 0;
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Diag_GetOSVersion(JNIEnv *env, jobject object, va_list args)
{
	return (*env)->NewStringUTF(env, "GNU/Linux");
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Diag_GetHardwareModel(JNIEnv *env, jobject object, va_list args)
{
	return (*env)->NewStringUTF(env, "Apple IPhone");
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Diag_GetDeviceMODEL(JNIEnv *env, jobject object, va_list args)
{
	return (*env)->NewStringUTF(env, "IPhone 4s");
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Diag_GetNetworkType(JNIEnv *env, jobject object, va_list args)
{
	return (*env)->NewStringUTF(env, "UNKNOWN");
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Diag_GetPrimaryMACAddress(JNIEnv *env, jobject object, va_list args)
{
	return (*env)->NewStringUTF(env, "00:00:00:00:00:00");
}

jstring com_popcap_SexyAppFramework_AndroidGameApp_Diag_GetDeviceIMEI(JNIEnv *env, jobject object, va_list args)
{
	return (*env)->NewStringUTF(env, "");
}

jlong com_popcap_SexyAppFramework_AndroidGameApp_Diag_GetUsedMemory(JNIEnv *env, jobject object, va_list args)
{
	struct mallinfo2 mi = mallinfo2();
	return mi.uordblks;
}

jlong com_popcap_SexyAppFramework_AndroidGameApp_Diag_GetAvailMemory(JNIEnv *env, jobject object, va_list args)
{
	long pages = sysconf(_SC_AVPHYS_PAGES);
	long page_size = sysconf(_SC_PAGE_SIZE);

	return pages * page_size;
}

jboolean com_popcap_SexyAppFramework_TWGameAd_IsMediaAvailable(JNIEnv *env, jobject object, va_list args)
{
	return JNI_FALSE;
}

void com_popcap_SexyAppFramework_TWGameAd_LoadBanner(JNIEnv *env, jobject object, va_list args)
{
	return;
}

void com_popcap_SexyAppFramework_TWGameAd_CloseBanner(JNIEnv *env, jobject object, va_list args)
{
	return;
}

void com_popcap_SexyAppFramework_AndroidHttpTransaction_SetTimeout(JNIEnv *env, jobject object, va_list args)
{
	//jint seconds = va_arg(args, jint);
	return;
}

void com_popcap_SexyAppFramework_AndroidHttpTransaction_SetRequestHeader(JNIEnv *env, jobject object, va_list args)
{
	//const char *name = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	//const char *value = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	return;
}

void com_popcap_SexyAppFramework_AndroidHttpTransaction_SetRequestBody(JNIEnv *env, jobject object, va_list args)
{
	//jbyte *body = (*env)->GetByteArrayElements(env, va_arg(args, jbyteArray), NULL);
	return;
}

void com_popcap_SexyAppFramework_AndroidHttpTransaction_Start(JNIEnv *env, jobject object, va_list args)
{
	return;
}

void com_popcap_SexyAppFramework_AndroidAchievementDriverManager_DoSetAchievement(JNIEnv *env, jobject object, va_list args)
{
	//const char *id = (*env)->GetStringUTFChars(env, va_arg(args, jstring), NULL);
	//jint type = va_arg(args, jstring);
	//jdouble value = va_arg(args, jdouble);
	//placeholder
	return;
}
