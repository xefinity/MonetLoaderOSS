#include "android.h"
#include "random.h"
#include "str.h"

#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <jni.h>

#ifdef NEW_INPUT_SYSTEM
#include "InputSystem.dex.inl"
#endif

namespace {
jobject g_context = nullptr;
jobject g_classloader = nullptr;

jobject g_clipboard_manager = nullptr;
jclass g_clip_data_class = nullptr;

#ifdef NEW_INPUT_SYSTEM
jclass g_input_system = nullptr;
#endif

void clear_jni_exception(JNIEnv* env)
{
    if (env != nullptr && env->ExceptionCheck()) {
        env->ExceptionClear();
    }
}

bool jni_failed(JNIEnv* env)
{
    return env == nullptr || env->ExceptionCheck();
}

void store_package_name()
{
    std::ifstream f{"/proc/self/cmdline"};

    if (f.is_open()) {
        std::getline(f, andutils::get_package_name(), '\0');
        f.close();
    }
}

void store_library_name()
{
    Dl_info info{};

    if (dladdr(
            reinterpret_cast<void*>(store_library_name),
            &info
        ) != 0 &&
        info.dli_fname != nullptr) {
        andutils::get_library_name() = info.dli_fname;
    }
}

std::string jni_get_string(JNIEnv* env, jstring str)
{
    if (env == nullptr || str == nullptr) {
        return "";
    }

    const char* chars = env->GetStringUTFChars(str, nullptr);

    if (chars == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return "";
    }

    std::string result(chars);

    env->ReleaseStringUTFChars(str, chars);

    return result;
}

void jni_init_context_and_classloader(JNIEnv* env)
{
    if (env == nullptr) {
        return;
    }

    jclass c_activity_thread = env->FindClass(
        "android/app/ActivityThread"
    );

    if (c_activity_thread == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jmethodID m_current_activity_thread = env->GetStaticMethodID(
        c_activity_thread,
        "currentActivityThread",
        "()Landroid/app/ActivityThread;"
    );

    jmethodID m_get_application = env->GetMethodID(
        c_activity_thread,
        "getApplication",
        "()Landroid/app/Application;"
    );

    if (m_current_activity_thread == nullptr ||
        m_get_application == nullptr ||
        jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_activity_thread);
        return;
    }

    jobject o_current_thread = env->CallStaticObjectMethod(
        c_activity_thread,
        m_current_activity_thread
    );

    if (o_current_thread == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_activity_thread);
        return;
    }

    jobject o_context = env->CallObjectMethod(
        o_current_thread,
        m_get_application
    );

    if (o_context == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(o_current_thread);
        env->DeleteLocalRef(c_activity_thread);
        return;
    }

    jobject new_context = env->NewGlobalRef(o_context);

    env->DeleteLocalRef(o_context);
    env->DeleteLocalRef(o_current_thread);
    env->DeleteLocalRef(c_activity_thread);

    if (new_context == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    if (g_context != nullptr) {
        env->DeleteGlobalRef(g_context);
    }

    g_context = new_context;

    jclass c_context = env->GetObjectClass(g_context);

    if (c_context == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jmethodID m_get_classloader = env->GetMethodID(
        c_context,
        "getClassLoader",
        "()Ljava/lang/ClassLoader;"
    );

    if (m_get_classloader == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_context);
        return;
    }

    jobject o_classloader = env->CallObjectMethod(
        g_context,
        m_get_classloader
    );

    env->DeleteLocalRef(c_context);

    if (o_classloader == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jobject new_classloader = env->NewGlobalRef(o_classloader);

    env->DeleteLocalRef(o_classloader);

    if (new_classloader == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    if (g_classloader != nullptr) {
        env->DeleteGlobalRef(g_classloader);
    }

    g_classloader = new_classloader;
}

void jni_init_external_storage(JNIEnv* env)
{
    if (env == nullptr || g_context == nullptr) {
        return;
    }

    jclass c_context = env->GetObjectClass(g_context);

    if (c_context == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jmethodID m_get_external_files_dir = env->GetMethodID(
        c_context,
        "getExternalFilesDir",
        "(Ljava/lang/String;)Ljava/io/File;"
    );

    jmethodID m_get_external_media_dirs = env->GetMethodID(
        c_context,
        "getExternalMediaDirs",
        "()[Ljava/io/File;"
    );

    if (m_get_external_files_dir == nullptr ||
        m_get_external_media_dirs == nullptr ||
        jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_context);
        return;
    }

    jobject o_external_files = env->CallObjectMethod(
        g_context,
        m_get_external_files_dir,
        nullptr
    );

    if (o_external_files == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_context);
        return;
    }

    jobjectArray o_external_media_array =
        static_cast<jobjectArray>(
            env->CallObjectMethod(
                g_context,
                m_get_external_media_dirs
            )
        );

    if (o_external_media_array == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(o_external_files);
        env->DeleteLocalRef(c_context);
        return;
    }

    jobject o_external_media = nullptr;

    if (env->GetArrayLength(o_external_media_array) > 0) {
        o_external_media = env->GetObjectArrayElement(
            o_external_media_array,
            0
        );
    }

    env->DeleteLocalRef(o_external_media_array);
    env->DeleteLocalRef(c_context);

    jclass c_file = env->GetObjectClass(o_external_files);

    if (c_file == nullptr || jni_failed(env)) {
        clear_jni_exception(env);

        if (o_external_media != nullptr) {
            env->DeleteLocalRef(o_external_media);
        }

        env->DeleteLocalRef(o_external_files);
        return;
    }

    jmethodID m_get_canonical_path = env->GetMethodID(
        c_file,
        "getCanonicalPath",
        "()Ljava/lang/String;"
    );

    if (m_get_canonical_path == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_file);

        if (o_external_media != nullptr) {
            env->DeleteLocalRef(o_external_media);
        }

        env->DeleteLocalRef(o_external_files);
        return;
    }

    jstring s_external_files_path =
        static_cast<jstring>(
            env->CallObjectMethod(
                o_external_files,
                m_get_canonical_path
            )
        );

    jstring s_external_media_path = nullptr;

    if (o_external_media != nullptr && !jni_failed(env)) {
        s_external_media_path =
            static_cast<jstring>(
                env->CallObjectMethod(
                    o_external_media,
                    m_get_canonical_path
                )
            );
    }

    if (jni_failed(env)) {
        clear_jni_exception(env);
    }

    if (s_external_files_path != nullptr) {
        andutils::jni::get_external_storage() =
            jni_get_string(env, s_external_files_path);

        env->DeleteLocalRef(s_external_files_path);
    }

    if (s_external_media_path != nullptr) {
        andutils::jni::get_external_media() =
            jni_get_string(env, s_external_media_path);

        env->DeleteLocalRef(s_external_media_path);
    }

    env->DeleteLocalRef(c_file);

    if (o_external_media != nullptr) {
        env->DeleteLocalRef(o_external_media);
    }

    env->DeleteLocalRef(o_external_files);
}

void jni_init_clipboard(JNIEnv* env)
{
    if (env == nullptr || g_context == nullptr) {
        return;
    }

    jclass c_context = env->GetObjectClass(g_context);

    if (c_context == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jmethodID m_get_system_service = env->GetMethodID(
        c_context,
        "getSystemService",
        "(Ljava/lang/String;)Ljava/lang/Object;"
    );

    if (m_get_system_service == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_context);
        return;
    }

    jstring s_clipboard_service = env->NewStringUTF("clipboard");

    if (s_clipboard_service == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_context);
        return;
    }

    jobject o_clipboard_manager = env->CallObjectMethod(
        g_context,
        m_get_system_service,
        s_clipboard_service
    );

    env->DeleteLocalRef(s_clipboard_service);
    env->DeleteLocalRef(c_context);

    if (o_clipboard_manager == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jobject new_clipboard_manager = env->NewGlobalRef(
        o_clipboard_manager
    );

    env->DeleteLocalRef(o_clipboard_manager);

    if (new_clipboard_manager == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    if (g_clipboard_manager != nullptr) {
        env->DeleteGlobalRef(g_clipboard_manager);
    }

    g_clipboard_manager = new_clipboard_manager;

    jclass c_clip_data = env->FindClass(
        "android/content/ClipData"
    );

    if (c_clip_data == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jclass new_clip_data_class =
        static_cast<jclass>(env->NewGlobalRef(c_clip_data));

    env->DeleteLocalRef(c_clip_data);

    if (new_clip_data_class == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    if (g_clip_data_class != nullptr) {
        env->DeleteGlobalRef(g_clip_data_class);
    }

    g_clip_data_class = new_clip_data_class;
}
// Returns a local reference to ClassLoader.
jobject jni_load_dex(JNIEnv* env, void* data, std::size_t length)
{
    if (env == nullptr || data == nullptr || length == 0 ||
        g_classloader == nullptr) {
        return nullptr;
    }

    jclass c_memory_dexloader = env->FindClass(
        "dalvik/system/InMemoryDexClassLoader"
    );

    if (c_memory_dexloader != nullptr && !jni_failed(env)) {
        jmethodID m_init = env->GetMethodID(
            c_memory_dexloader,
            "<init>",
            "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V"
        );

        if (m_init != nullptr && !jni_failed(env)) {
            jobject o_byte_buffer = env->NewDirectByteBuffer(
                data,
                static_cast<jlong>(length)
            );

            if (o_byte_buffer != nullptr && !jni_failed(env)) {
                jobject o_classloader = env->NewObject(
                    c_memory_dexloader,
                    m_init,
                    o_byte_buffer,
                    g_classloader
                );

                env->DeleteLocalRef(o_byte_buffer);
                env->DeleteLocalRef(c_memory_dexloader);

                if (o_classloader != nullptr && !jni_failed(env)) {
                    return o_classloader;
                }

                clear_jni_exception(env);
                return nullptr;
            }
        }

        clear_jni_exception(env);
        env->DeleteLocalRef(c_memory_dexloader);
    } else {
        clear_jni_exception(env);
    }

    std::filesystem::path base_path = "/data/data";
    base_path /= andutils::get_package_name();
    base_path /= "code_cache";

    std::error_code ec;
    std::filesystem::create_directories(base_path, ec);

    if (ec) {
        return nullptr;
    }

    std::filesystem::path file_path;

    do {
        file_path = base_path /
            (randutils::string(
                10,
                "0123456789ABCDEFGHIKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_"
            ) + ".dex");
    } while (std::filesystem::exists(file_path));

    std::FILE* fp = std::fopen(file_path.c_str(), "wb");

    if (fp == nullptr) {
        return nullptr;
    }

    const std::size_t written = std::fwrite(data, 1, length, fp);
    std::fclose(fp);

    if (written != length) {
        std::filesystem::remove(file_path, ec);
        return nullptr;
    }

    jclass c_path_classloader = env->FindClass(
        "dalvik/system/PathClassLoader"
    );

    if (c_path_classloader == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        std::filesystem::remove(file_path, ec);
        return nullptr;
    }

    jmethodID m_init = env->GetMethodID(
        c_path_classloader,
        "<init>",
        "(Ljava/lang/String;Ljava/lang/ClassLoader;)V"
    );

    if (m_init == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_path_classloader);
        std::filesystem::remove(file_path, ec);
        return nullptr;
    }

    jstring s_file_path = env->NewStringUTF(
        file_path.c_str()
    );

    if (s_file_path == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_path_classloader);
        std::filesystem::remove(file_path, ec);
        return nullptr;
    }

    jobject o_classloader = env->NewObject(
        c_path_classloader,
        m_init,
        s_file_path,
        g_classloader
    );

    env->DeleteLocalRef(s_file_path);
    env->DeleteLocalRef(c_path_classloader);

    std::filesystem::remove(file_path, ec);

    if (o_classloader == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return nullptr;
    }

    return o_classloader;
}

jclass jni_load_class(
    JNIEnv* env,
    jobject classloader,
    const char* classname
)
{
    if (env == nullptr || classloader == nullptr ||
        classname == nullptr) {
        return nullptr;
    }

    jclass c_classloader = env->FindClass(
        "java/lang/ClassLoader"
    );

    if (c_classloader == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return nullptr;
    }

    jmethodID m_load_class = env->GetMethodID(
        c_classloader,
        "loadClass",
        "(Ljava/lang/String;Z)Ljava/lang/Class;"
    );

    if (m_load_class == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_classloader);
        return nullptr;
    }

    jstring s_classname = env->NewStringUTF(classname);

    if (s_classname == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_classloader);
        return nullptr;
    }

    jobject o_class = env->CallObjectMethod(
        classloader,
        m_load_class,
        s_classname,
        JNI_TRUE
    );

    env->DeleteLocalRef(s_classname);
    env->DeleteLocalRef(c_classloader);

    if (o_class == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return nullptr;
    }

    return static_cast<jclass>(o_class);
}

float jni_get_dpi(JNIEnv* env)
{
    if (env == nullptr) {
        return 0.0f;
    }

    jclass c_resources = env->FindClass(
        "android/content/res/Resources"
    );

    jclass c_dpy_metrics = env->FindClass(
        "android/util/DisplayMetrics"
    );

    if (c_resources == nullptr || c_dpy_metrics == nullptr ||
        jni_failed(env)) {
        clear_jni_exception(env);

        if (c_resources != nullptr) {
            env->DeleteLocalRef(c_resources);
        }

        if (c_dpy_metrics != nullptr) {
            env->DeleteLocalRef(c_dpy_metrics);
        }

        return 0.0f;
    }

    jmethodID m_get_system = env->GetStaticMethodID(
        c_resources,
        "getSystem",
        "()Landroid/content/res/Resources;"
    );

    if (m_get_system == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_dpy_metrics);
        env->DeleteLocalRef(c_resources);
        return 0.0f;
    }

    jobject o_system = env->CallStaticObjectMethod(
        c_resources,
        m_get_system
    );

    if (o_system == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_dpy_metrics);
        env->DeleteLocalRef(c_resources);
        return 0.0f;
    }

    jmethodID m_get_dpy_metrics = env->GetMethodID(
        c_resources,
        "getDisplayMetrics",
        "()Landroid/util/DisplayMetrics;"
    );

    if (m_get_dpy_metrics == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(o_system);
        env->DeleteLocalRef(c_dpy_metrics);
        env->DeleteLocalRef(c_resources);
        return 0.0f;
    }

    jobject o_dpy_metrics = env->CallObjectMethod(
        o_system,
        m_get_dpy_metrics
    );

    if (o_dpy_metrics == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(o_system);
        env->DeleteLocalRef(c_dpy_metrics);
        env->DeleteLocalRef(c_resources);
        return 0.0f;
    }

    jfieldID f_ydpi = env->GetFieldID(
        c_dpy_metrics,
        "ydpi",
        "F"
    );

    float ydpi = 0.0f;

    if (f_ydpi != nullptr && !jni_failed(env)) {
        ydpi = env->GetFloatField(
            o_dpy_metrics,
            f_ydpi
        );

        if (jni_failed(env)) {
            clear_jni_exception(env);
            ydpi = 0.0f;
        }
    } else {
        clear_jni_exception(env);
    }

    env->DeleteLocalRef(o_system);
    env->DeleteLocalRef(o_dpy_metrics);
    env->DeleteLocalRef(c_dpy_metrics);
    env->DeleteLocalRef(c_resources);

    return ydpi;
}
}
void andutils::init()
{
    store_package_name();
    store_library_name();
}

std::string& andutils::get_package_name()
{
    static std::string package_name;
    return package_name;
}

std::string& andutils::get_library_name()
{
    static std::string library_name;
    return library_name;
}

float& andutils::jni::get_dpi()
{
    static float dpi = 0.0f;
    return dpi;
}

std::string& andutils::jni::get_external_storage()
{
    static std::string external_storage;
    return external_storage;
}

std::string& andutils::jni::get_external_media()
{
    static std::string external_media;
    return external_media;
}

std::string andutils::jni::get_clipboard(JNIEnv* env)
{
    if (env == nullptr ||
        g_clipboard_manager == nullptr ||
        g_context == nullptr) {
        return "";
    }

    jclass c_clipboard_manager = env->GetObjectClass(
        g_clipboard_manager
    );

    if (c_clipboard_manager == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return "";
    }

    jmethodID m_get_primary_clip = env->GetMethodID(
        c_clipboard_manager,
        "getPrimaryClip",
        "()Landroid/content/ClipData;"
    );

    if (m_get_primary_clip == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_clipboard_manager);
        return "";
    }

    jobject primary_clip = env->CallObjectMethod(
        g_clipboard_manager,
        m_get_primary_clip
    );

    if (primary_clip == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_clipboard_manager);
        return "";
    }

    jclass c_clip_data = env->GetObjectClass(primary_clip);

    if (c_clip_data == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(primary_clip);
        env->DeleteLocalRef(c_clipboard_manager);
        return "";
    }

    jmethodID m_get_item_at = env->GetMethodID(
        c_clip_data,
        "getItemAt",
        "(I)Landroid/content/ClipData$Item;"
    );

    if (m_get_item_at == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_clip_data);
        env->DeleteLocalRef(primary_clip);
        env->DeleteLocalRef(c_clipboard_manager);
        return "";
    }

    jobject clip_item = env->CallObjectMethod(
        primary_clip,
        m_get_item_at,
        0
    );

    env->DeleteLocalRef(c_clip_data);
    env->DeleteLocalRef(primary_clip);

    if (clip_item == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_clipboard_manager);
        return "";
    }

    jclass c_clip_item = env->GetObjectClass(clip_item);

    if (c_clip_item == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(clip_item);
        env->DeleteLocalRef(c_clipboard_manager);
        return "";
    }

    jmethodID m_coerce_to_text = env->GetMethodID(
        c_clip_item,
        "coerceToText",
        "(Landroid/content/Context;)Ljava/lang/CharSequence;"
    );

    if (m_coerce_to_text == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_clip_item);
        env->DeleteLocalRef(clip_item);
        env->DeleteLocalRef(c_clipboard_manager);
        return "";
    }

    jobject text_char_sequence = env->CallObjectMethod(
        clip_item,
        m_coerce_to_text,
        g_context
    );

    env->DeleteLocalRef(c_clip_item);
    env->DeleteLocalRef(clip_item);

    if (text_char_sequence == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_clipboard_manager);
        return "";
    }

    jclass c_char_sequence = env->GetObjectClass(
        text_char_sequence
    );

    if (c_char_sequence == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(text_char_sequence);
        env->DeleteLocalRef(c_clipboard_manager);
        return "";
    }

    jmethodID m_to_string = env->GetMethodID(
        c_char_sequence,
        "toString",
        "()Ljava/lang/String;"
    );

    if (m_to_string == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(c_char_sequence);
        env->DeleteLocalRef(text_char_sequence);
        env->DeleteLocalRef(c_clipboard_manager);
        return "";
    }

    jstring text = static_cast<jstring>(
        env->CallObjectMethod(
            text_char_sequence,
            m_to_string
        )
    );

    std::string result;

    if (text != nullptr && !jni_failed(env)) {
        result = jni_get_string(env, text);
        env->DeleteLocalRef(text);
    } else {
        clear_jni_exception(env);
    }

    env->DeleteLocalRef(c_char_sequence);
    env->DeleteLocalRef(text_char_sequence);
    env->DeleteLocalRef(c_clipboard_manager);

    return result;
}

void andutils::jni::set_clipboard(JNIEnv* env, const char* value)
{
    if (env == nullptr ||
        value == nullptr ||
        g_clipboard_manager == nullptr ||
        g_clip_data_class == nullptr) {
        return;
    }

    jmethodID m_new_plaintext = env->GetStaticMethodID(
        g_clip_data_class,
        "newPlainText",
        "(Ljava/lang/CharSequence;Ljava/lang/CharSequence;)Landroid/content/ClipData;"
    );

    if (m_new_plaintext == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jstring label = env->NewStringUTF("default");
    jstring text = env->NewStringUTF(value);

    if (label == nullptr || text == nullptr || jni_failed(env)) {
        clear_jni_exception(env);

        if (label != nullptr) {
            env->DeleteLocalRef(label);
        }

        if (text != nullptr) {
            env->DeleteLocalRef(text);
        }

        return;
    }

    jobject clip = env->CallStaticObjectMethod(
        g_clip_data_class,
        m_new_plaintext,
        label,
        text
    );

    env->DeleteLocalRef(label);
    env->DeleteLocalRef(text);

    if (clip == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jclass c_clipboard_manager = env->GetObjectClass(
        g_clipboard_manager
    );

    if (c_clipboard_manager == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        env->DeleteLocalRef(clip);
        return;
    }

    jmethodID m_set_primary_clip = env->GetMethodID(
        c_clipboard_manager,
        "setPrimaryClip",
        "(Landroid/content/ClipData;)V"
    );

    if (m_set_primary_clip != nullptr && !jni_failed(env)) {
        env->CallVoidMethod(
            g_clipboard_manager,
            m_set_primary_clip,
            clip
        );
    }

    clear_jni_exception(env);

    env->DeleteLocalRef(c_clipboard_manager);
    env->DeleteLocalRef(clip);
}

#ifdef NEW_INPUT_SYSTEM

void andutils::jni::input_init(JNIEnv* env)
{
    if (env == nullptr || g_input_system == nullptr) {
        return;
    }

    jmethodID method = env->GetStaticMethodID(
        g_input_system,
        "init",
        "()V"
    );

    if (method == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    env->CallStaticVoidMethod(g_input_system, method);
    clear_jni_exception(env);
}

void andutils::jni::input_start(
    JNIEnv* env,
    const char* text,
    bool multiline,
    jint cursor
)
{
    if (env == nullptr ||
        g_input_system == nullptr ||
        text == nullptr) {
        return;
    }

    jmethodID method = env->GetStaticMethodID(
        g_input_system,
        "startInput",
        "(Ljava/lang/String;ZI)V"
    );

    if (method == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jstring s_text = env->NewStringUTF(text);

    if (s_text == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    env->CallStaticVoidMethod(
        g_input_system,
        method,
        s_text,
        static_cast<jboolean>(multiline),
        cursor
    );

    clear_jni_exception(env);
    env->DeleteLocalRef(s_text);
}

void andutils::jni::input_end(JNIEnv* env)
{
    if (env == nullptr || g_input_system == nullptr) {
        return;
    }

    jmethodID method = env->GetStaticMethodID(
        g_input_system,
        "endInput",
        "(I)V"
    );

    if (method == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    env->CallStaticVoidMethod(
        g_input_system,
        method,
        static_cast<jint>(INPUT_DEACTIVATED)
    );

    clear_jni_exception(env);
}

andutils::jni::InputStatus andutils::jni::input_status(JNIEnv* env)
{
    if (env == nullptr || g_input_system == nullptr) {
        return INPUT_DEACTIVATED;
    }

    jmethodID method = env->GetStaticMethodID(
        g_input_system,
        "getStatus",
        "()I"
    );

    if (method == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return INPUT_DEACTIVATED;
    }

    jint result = env->CallStaticIntMethod(
        g_input_system,
        method
    );

    if (jni_failed(env)) {
        clear_jni_exception(env);
        return INPUT_DEACTIVATED;
    }

    return static_cast<InputStatus>(result);
}

void andutils::jni::input_set_text(JNIEnv* env, const char* text)
{
    if (env == nullptr ||
        g_input_system == nullptr ||
        text == nullptr) {
        return;
    }

    jmethodID method = env->GetStaticMethodID(
        g_input_system,
        "setText",
        "(Ljava/lang/String;)V"
    );

    if (method == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    jstring s_text = env->NewStringUTF(text);

    if (s_text == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    env->CallStaticVoidMethod(
        g_input_system,
        method,
        s_text
    );

    clear_jni_exception(env);
    env->DeleteLocalRef(s_text);
}

std::string andutils::jni::input_get_text(JNIEnv* env)
{
    if (env == nullptr || g_input_system == nullptr) {
        return "";
    }

    jmethodID method = env->GetStaticMethodID(
        g_input_system,
        "getText",
        "()Ljava/lang/String;"
    );

    if (method == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return "";
    }

    jstring s_text = static_cast<jstring>(
        env->CallStaticObjectMethod(
            g_input_system,
            method
        )
    );

    if (s_text == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return "";
    }

    std::string result = jni_get_string(env, s_text);

    env->DeleteLocalRef(s_text);

    return result;
}

void andutils::jni::input_set_selection(
    JNIEnv* env,
    jint start,
    jint end
)
{
    if (env == nullptr || g_input_system == nullptr) {
        return;
    }

    jmethodID method = env->GetStaticMethodID(
        g_input_system,
        "setSelection",
        "(II)V"
    );

    if (method == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return;
    }

    env->CallStaticVoidMethod(
        g_input_system,
        method,
        start,
        end
    );

    clear_jni_exception(env);
}

std::pair<int, int> andutils::jni::input_get_selection(JNIEnv* env)
{
    if (env == nullptr || g_input_system == nullptr) {
        return {0, 0};
    }

    jmethodID method = env->GetStaticMethodID(
        g_input_system,
        "getSelection",
        "()J"
    );

    if (method == nullptr || jni_failed(env)) {
        clear_jni_exception(env);
        return {0, 0};
    }

    jlong packed_value = env->CallStaticLongMethod(
        g_input_system,
        method
    );

    if (jni_failed(env)) {
        clear_jni_exception(env);
        return {0, 0};
    }

    return {
        static_cast<int>(packed_value >> 32),
        static_cast<int>(packed_value)
    };
}

#endif

void andutils::jni::init_jni(JNIEnv* env)
{
    if (env == nullptr) {
        return;
    }

    if (env->GetJavaVM(&andutils::java_getter::vm()) != JNI_OK) {
        return;
    }

    jni_init_context_and_classloader(env);

    if (g_context == nullptr || g_classloader == nullptr) {
        return;
    }

    jni_init_external_storage(env);
    jni_init_clipboard(env);

    andutils::jni::get_dpi() = jni_get_dpi(env);

#ifdef NEW_INPUT_SYSTEM

    for (auto& i : input_system_data_xor_0xcc) {
        i ^= 0xCC;
    }

    jobject o_classloader = jni_load_dex(
        env,
        input_system_data_xor_0xcc,
        sizeof(input_system_data_xor_0xcc)
    );

    for (auto& i : input_system_data_xor_0xcc) {
        i ^= 0xCC;
    }

    if (o_classloader != nullptr && !jni_failed(env)) {
        jclass c_input_system = jni_load_class(
            env,
            o_classloader,
            "InputSystem"
        );

        if (c_input_system != nullptr && !jni_failed(env)) {
            jclass new_input_system =
                static_cast<jclass>(
                    env->NewGlobalRef(c_input_system)
                );

            env->DeleteLocalRef(c_input_system);

            if (new_input_system != nullptr && !jni_failed(env)) {
                if (g_input_system != nullptr) {
                    env->DeleteGlobalRef(g_input_system);
                }

                g_input_system = new_input_system;
            } else {
                clear_jni_exception(env);
            }
        } else {
            clear_jni_exception(env);
        }

        env->DeleteLocalRef(o_classloader);
    } else {
        clear_jni_exception(env);
    }

    std::memset(
        input_system_data_xor_0xcc,
        0,
        sizeof(input_system_data_xor_0xcc)
    );

#endif
}
