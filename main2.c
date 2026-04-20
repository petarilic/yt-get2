#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <commctrl.h>
#include <shlobj.h>
#include <fcntl.h>
#include <io.h>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

#define MAINICON 1

/* Force Windows subsystem (no console window) - use -mwindows linker flag */

/* ================== TYPE DEFINITIONS ================== */

typedef void (*OutputCallback)(const char*);

/* ================== CONTROL IDs ================== */

#define ID_INPUT_URL       101
#define ID_FORMAT_LABEL    102
#define ID_FORMAT_COMBO    103
#define ID_OUTPUT_LABEL    104
#define ID_OUTPUT_PATH     105
#define ID_BROWSE_BUTTON   106
#define ID_DOWNLOAD_BUTTON 107
#define ID_CANCEL_BUTTON   108
#define ID_CLEAR_BUTTON    109
#define ID_PROGRESS_BAR    110
#define ID_OVERALL_PROGRESS_BAR 111
#define ID_STATUS_BAR      112
#define ID_OUTPUT_LIST     113
#define ID_QUEUE_LABEL     114
#define ID_QUEUE_LIST      115
#define ID_STOP_BUTTON     116

/* ================== STRUCTURE DEFINITIONS ================== */

/* Main window controls container */
typedef struct {
    HWND hInputUrl;
    HWND hFormatCombo;
    HWND hOutputPath;
    HWND hCurrentProgressBar;
    HWND hOverallProgressBar;
    HWND hUrlLabel;
    HWND hFormatLabel;
    HWND hOutputLabel;
    HWND hCurrentLabel;
    HWND hOverallLabel;
    HWND hOutputLogLabel;
    HWND hQueueLabel;
    HWND hStatusBar;
    HWND hOutputList;
    HWND hQueueList;
    HWND hMainWindow;
    HWND hDownloadButton;
    HWND hCancelButton;
    HWND hBrowseButton;
    HWND hClearButton;
} MainWindowControls;

/* ================== CONSTANTS ================== */

#define TITLE_LEN          192
#define PATH_LEN           512
#define CMD_LEN            1024
#define MAX_URLS          100

/* ================== GLOBAL VARIABLES ================== */

static OutputCallback g_output = NULL;

/* Main window controls */
static MainWindowControls g_ctrl = {0};

/* Shutdown flag */
static volatile int g_shutting_down = 0;

static HINSTANCE g_hInstance = NULL;
static HANDLE g_hWorkerThread = NULL;
static volatile int g_cancelRequested = 0;
static int g_downloadInProgress = 0;
static char g_outputDir[PATH_LEN] = {0};

static int g_totalVideos = 1;
static int g_currentVideoIndex = 0;
static int g_currentVideoCompleted = 0;
static int g_highestVideoIndex = 0;
static char g_currentFilename[PATH_LEN] = {0};
static char g_prevVideoBase[PATH_LEN] = {0};

/* Queue state */
typedef struct {
    char url[TITLE_LEN];
    char status[64];
} QueueItem;

static QueueItem g_queue[MAX_URLS];
static int g_queueCount = 0;
static int g_currentIndex = -1;

/* ================== HELPER FUNCTIONS ================== */

/* Forward declarations for hidden process functions */
static FILE* popen_hidden(const char* cmd);
static int pclose_hidden(FILE* fp);

/* Forward declarations for utility functions */
void get_default_output_dir(char* buffer, int size);
void get_full_timestamp(char* buffer, int size);
void start_log_session(void);
void end_log_session(void);
void log_to_file(const char* text);

/* Extract basename from full path (without extension) */
static void extract_basename(const char* fullpath, char* base, size_t base_size)
{
    const char* filename = strrchr(fullpath, '\\');
    if (filename) filename++;
    else filename = fullpath;
    
    size_t len = strlen(filename);
    if (len >= base_size) len = base_size - 1;
    memcpy(base, filename, len);
    base[len] = '\0';
    
    /* Strip extension */
    char* dot = strrchr(base, '.');
    if (dot) *dot = '\0';
}

/* Build a single yt-dlp command string */
static void build_ytdlp_command(const char* url, const char* format, const char* output_dir, 
                                char* cmd_buf, size_t cmd_size, int is_playlist)
{
    char outtmpl[PATH_LEN];
    snprintf(outtmpl, sizeof(outtmpl), "%s\\%%(title)s.%%(ext)s", output_dir);
    
    if (strcmp(format, "mp3") == 0) {
        if (is_playlist) {
            snprintf(cmd_buf, cmd_size,
                "yt-dlp --newline -x --audio-format mp3 --output \"%s\" \"%s\" 2>&1",
                outtmpl, url);
        } else {
            snprintf(cmd_buf, cmd_size,
                "yt-dlp --newline --no-playlist -x --audio-format mp3 --output \"%s\" \"%s\" 2>&1",
                outtmpl, url);
        }
    } else {
        if (is_playlist) {
            snprintf(cmd_buf, cmd_size,
                "yt-dlp --newline -f best[ext=mp4]/best --output \"%s\" \"%s\" 2>&1",
                outtmpl, url);
        } else {
            snprintf(cmd_buf, cmd_size,
                "yt-dlp --newline --no-playlist -f best[ext=mp4]/best --output \"%s\" \"%s\" 2>&1",
                outtmpl, url);
        }
    }
}

/* Fetch a metadata value using yt-dlp's --print */
static int fetch_metadata(const char* url, const char* key, char* buffer, size_t buf_size)
{
    char cmd[CMD_LEN];
    snprintf(cmd, sizeof(cmd), "yt-dlp.exe --print \"%%(%s)s\" --no-warnings \"%s\"", key, url);
    
    FILE* fp = popen_hidden(cmd);
    if (!fp) return 0;
    
    int success = 0;
    if (fgets(buffer, (int)buf_size, fp)) {
        char* nl = strchr(buffer, '\n');
        if (nl) *nl = '\0';
        success = 1;
    }
    
    pclose_hidden(fp);
    return success;
}

static int parse_download_percent(const char* line, double* percent)
{
    const char* pct = strstr(line, "%");
    if (!pct) {
        *percent = -1.0;
        return 0;
    }
    
    const char* p = pct;
    while (p > line) {
        char c = p[-1];
        if ((c >= '0' && c <= '9') || c == '.') p--;
        else break;
    }
    
    int len = (int)(pct - p);
    if (len <= 0 || len >= 20) {
        *percent = -1.0;
        return 0;
    }
    
    double val = 0.0;
    char numbuf[20];
    memcpy(numbuf, p, len);
    numbuf[len] = '\0';
    char* endptr;
    val = strtod(numbuf, &endptr);
    if (endptr == numbuf || val > 100.0) {
        *percent = -1.0;
        return 0;
    }
    
    *percent = val;
    return 1;
}

/* ================== LOGGING ================== */

void get_timestamp(char* buffer, int size)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    snprintf(buffer, size, "[%02d:%02d:%02d]", st.wHour, st.wMinute, st.wSecond);
}

void log_msg(const char* fmt, ...)
{
    char buffer[1024];
    char ts[16];
    get_timestamp(ts, sizeof(ts));
    
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    
    char full_msg[1100];
    snprintf(full_msg, sizeof(full_msg), "%s %s", ts, buffer);
    
    if (g_output) {
        g_output(full_msg);
    } else {
        printf("%s", full_msg);
        fflush(stdout);
    }
}

void log_raw(const char* text)
{
    char ts[16];
    get_timestamp(ts, sizeof(ts));
    
    char full_msg[1024];
    snprintf(full_msg, sizeof(full_msg), "%s %s", ts, text);
    
    if (g_output) {
        g_output(full_msg);
    } else {
        printf("%s", full_msg);
        fflush(stdout);
    }
}

void log_info(const char* msg)
{
    log_msg("[INFO] %s\n", msg);
}

void log_error(const char* msg)
{
    log_msg("[ERROR] %s\n", msg);
}

void log_warn(const char* msg)
{
    log_msg("[WARNING] %s\n", msg);
}

void log_success(const char* msg)
{
    log_msg("[OK] %s\n", msg);
}

/* ================== DEBUG LOG FILE ================== */

static FILE* g_logfile = NULL;

void log_to_file(const char* text)
{
    if (g_logfile) {
        fprintf(g_logfile, "%s\n", text);
        fflush(g_logfile);
    }
}

void start_log_session(void)
{
    char cur_dir[PATH_LEN];
    GetCurrentDirectory(sizeof(cur_dir), cur_dir);
    char log_path[PATH_LEN];
    snprintf(log_path, sizeof(log_path), "%s\\log.txt", cur_dir);
    
    g_logfile = fopen(log_path, "a");
    if (g_logfile) {
        char timestamp[32];
        get_full_timestamp(timestamp, sizeof(timestamp));
        fprintf(g_logfile, "\n[%s] Log\n\n", timestamp);
        fflush(g_logfile);
    }
}

void end_log_session(void)
{
    if (g_logfile) {
        fclose(g_logfile);
        g_logfile = NULL;
    }
}

/* ================== PROGRESS DISPLAY ================== */

typedef struct {
    volatile int percent;
    volatile char spinner_char;
    HANDLE stop_event;
    int index;
    int total;
    char title[TITLE_LEN];
} ProgressDataCLI;

void display_progress(int index, int total, const char* title, int percent, char spinner)
{
    int bar_width = 20;
    int pos = percent * bar_width / 100;
    printf("\r[%d/%d] %-30.30s [%c] %3d%% [", 
           index + 1, total, title, spinner, percent);
    for (int i = 0; i < bar_width; i++) {
        putchar(i < pos ? '=' : ' ');
    }
    printf("]");
    fflush(stdout);
}

/* ================== GUI OUTPUT ================== */

#define WM_APPEND_OUTPUT (WM_USER + 100)
#define WM_UPDATE_STATUS  (WM_USER + 101)

void gui_output(const char* text)
{
    char* copy = _strdup(text);
    if (copy) {
        /* Strip trailing newlines for clean listbox display */
        size_t len = strlen(copy);
        while (len > 0 && (copy[len-1] == '\n' || copy[len-1] == '\r')) {
            copy[--len] = '\0';
        }
        /* Post to main window, not listbox - listbox doesn't handle custom messages */
        PostMessage(g_ctrl.hMainWindow, WM_APPEND_OUTPUT, 0, (LPARAM)copy);
        /* Also write to log file */
        log_to_file(copy);
    }
}

/* ================== HIDDEN PROCESS EXECUTION ================== */

/* Structure to track hidden processes for popen_hidden/pclose_hidden */
typedef struct {
    FILE* fp;
    HANDLE hProcess;
    HANDLE hThread;
} HiddenProcess;

static HiddenProcess g_hiddenProc = {0};

/* Run a command with no console window, capturing stdout/stderr */
static FILE* popen_hidden(const char* cmd)
{
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE hRead = NULL, hWrite = NULL;
    
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        return NULL;
    }
    
    /* Read handle not inherited by child */
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
    
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi = {0};
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    si.wShowWindow = SW_HIDE;
    
    char cmdLine[CMD_LEN];
    strncpy(cmdLine, cmd, sizeof(cmdLine) - 1);
    cmdLine[sizeof(cmdLine) - 1] = '\0';
    
    BOOL ok = CreateProcessA(
        NULL,
        cmdLine,
        NULL, NULL,
        TRUE,  /* inherit handles */
        CREATE_NO_WINDOW,
        NULL, NULL,
        &si, &pi
    );
    
    CloseHandle(hWrite);  /* parent closes write end */
    
    if (!ok) {
        CloseHandle(hRead);
        return NULL;
    }
    
    /* Convert pipe read handle to FILE* */
    int fd = _open_osfhandle((intptr_t)hRead, _O_RDONLY | _O_BINARY);
    if (fd < 0) {
        CloseHandle(hRead);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return NULL;
    }
    
    FILE* fp = _fdopen(fd, "r");
    if (!fp) {
        _close(fd);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return NULL;
    }
    
    /* Save process handles for later cleanup */
    g_hiddenProc.fp = fp;
    g_hiddenProc.hProcess = pi.hProcess;
    g_hiddenProc.hThread = pi.hThread;
    
    return fp;
}

/* Close hidden process and wait for termination */
static int pclose_hidden(FILE* fp)
{
    if (!fp) return -1;
    
    /* Close the stream (closes the read pipe) */
    fclose(fp);
    
    /* Wait for process to exit and cleanup handles */
    if (g_hiddenProc.hProcess) {
        WaitForSingleObject(g_hiddenProc.hProcess, INFINITE);
        DWORD exitCode = 0;
        GetExitCodeProcess(g_hiddenProc.hProcess, &exitCode);
        CloseHandle(g_hiddenProc.hProcess);
        CloseHandle(g_hiddenProc.hThread);
        g_hiddenProc.hProcess = NULL;
        g_hiddenProc.hThread = NULL;
    }
    
    g_hiddenProc.fp = NULL;
    return 0;
}

/* Run a command with no console window, no output capture */
static int run_hidden(const char* cmd)
{
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi = {0};
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    
    char cmdLine[CMD_LEN];
    strncpy(cmdLine, cmd, sizeof(cmdLine) - 1);
    cmdLine[sizeof(cmdLine) - 1] = '\0';
    
    if (!CreateProcessA(
            NULL,
            cmdLine,
            NULL, NULL,
            FALSE,   /* don't inherit handles */
            CREATE_NO_WINDOW,
            NULL, NULL,
            &si, &pi)) {
        return -1;
    }
    
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    
    return (int)exitCode;
}

/* ================== ZIP ARCHIVE ================== */

int create_zip_archive(const char* zipname, const char* dir, const char* ext)
{
    char cmd[CMD_LEN];
    char pattern[PATH_LEN];
    
    snprintf(pattern, sizeof(pattern), "%s\\*.%s", dir, ext);
    snprintf(cmd, sizeof(cmd),
        "powershell -Command \"Compress-Archive -Path '%s' -DestinationPath '%s' -Force\"",
        pattern, zipname);
    
    return run_hidden(cmd);
}

/* ================== UTILITY FUNCTIONS ================== */

void sanitize_filename(char* name)
{
    char* p = name;
    while (*p) {
        if (strchr("\\/:*?\"<>|", *p)) *p = '_';
        p++;
    }
}

int is_playlist(const char* url)
{
    return strstr(url, "list=") != NULL;
}

void get_default_output_dir(char* buffer, int size)
{
    char path[PATH_LEN];
    GetCurrentDirectory(sizeof(path), path);
    snprintf(buffer, size, "%s\\Downloads", path);
}

void get_full_timestamp(char* buffer, int size)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    snprintf(buffer, size, "%04d%02d%02d_%02d%02d%02d",
             st.wYear, st.wMonth, st.wDay,
             st.wHour, st.wMinute, st.wSecond);
}

/* ================== SESSION DIRECTORY ================== */

void create_session_dir(const char* url, const char* format, char* session_dir, int size)
{
    char playlist_title[128] = {0};
    char base_dir[PATH_LEN];
    char timestamp[32];
    char format_suffix[16];
    
    get_full_timestamp(timestamp, sizeof(timestamp));
    snprintf(format_suffix, sizeof(format_suffix), "_%s", format);
    
    get_default_output_dir(base_dir, sizeof(base_dir));
    
    char session_name[128];
    
    if (is_playlist(url)) {
        if (fetch_metadata(url, "playlist_title", playlist_title, sizeof(playlist_title)) && playlist_title[0]) {
            char* p = playlist_title;
            char* q = playlist_title;
            while (*p) {
                if (*p == ' ' || *p == '.' || *p == '/' || *p == '\\' || *p == ':' ||
                    *p == '*' || *p == '?' || *p == '"' || *p == '<' || *p == '>' || *p == '|')
                    p++;
                else if (*p >= 32)
                    *q++ = *p++;
                else
                    p++;
            }
            *q = '\0';
        }
        if (!playlist_title[0]) {
            snprintf(playlist_title, sizeof(playlist_title), "playlist");
        }
        snprintf(session_name, sizeof(session_name), "%s - %s%s", timestamp, playlist_title, format_suffix);
    } else {
        char video_id[64] = {0};
        if (fetch_metadata(url, "id", video_id, sizeof(video_id)) && video_id[0]) {
            snprintf(session_name, sizeof(session_name), "%s - video_%s%s", timestamp, video_id, format_suffix);
        } else {
            time_t now = time(NULL);
            snprintf(session_name, sizeof(session_name), "%s - video_%ld%s", timestamp, (long)now, format_suffix);
        }
    }
    
    snprintf(session_dir, size, "%s\\%s", base_dir, session_name);
    
    CreateDirectory(base_dir, NULL);
    CreateDirectory(session_dir, NULL);
}

/* ================== PLAYLIST DETECTION ================== */

int get_playlist_video_count(const char* url)
{
    char cmd[CMD_LEN];
    snprintf(cmd, sizeof(cmd), "yt-dlp --print \"%%(n_entries)s\" --no-warnings \"%s\"", url);
    
    FILE* fp = popen_hidden(cmd);
    if (!fp) {
        return 1;
    }
    
    char buffer[64];
    int count = 1;
    
    if (fgets(buffer, sizeof(buffer), fp)) {
        char* p = buffer;
        while (*p && (*p < '0' || *p > '9')) p++;
        count = atoi(p);
    }
    
    pclose_hidden(fp);
    return count > 0 ? count : 1;
}

/* ================== DOWNLOAD INFO PARSING ================== */

const char* get_format_description(const char* code)
{
    /* Common YouTube format codes */
    if (strcmp(code, "251") == 0) return "WebM VP9 Opus ~160kbps (medium quality)";
    if (strcmp(code, "140") == 0) return "M4A AAC ~128kbps (audio only)";
    if (strcmp(code, "250") == 0) return "WebM Opus ~70kbps (low quality audio)";
    if (strcmp(code, "249") == 0) return "WebM Opus ~50kbps (low quality audio)";
    if (strcmp(code, "171") == 0) return "WebM Vorbis ~128kbps (audio only)";
    if (strcmp(code, "160") == 0) return "MP4 144p (video only)";
    if (strcmp(code, "133") == 0) return "MP4 240p (video only)";
    if (strcmp(code, "134") == 0) return "MP4 360p (video only)";
    if (strcmp(code, "135") == 0) return "MP4 480p (video only)";
    if (strcmp(code, "136") == 0) return "MP4 720p (video only)";
    if (strcmp(code, "137") == 0) return "MP4 1080p (video only)";
    if (strcmp(code, "138") == 0) return "MP4 2160p (high quality)";
    if (strcmp(code, "22") == 0)  return "MP4 720p (standard)";
    if (strcmp(code, "18") == 0)  return "MP4 360p (standard)";
    if (strcmp(code, "17") == 0)  return "MP4 144p (standard)";
    return NULL; /* unknown format */
}

void enhance_format_info_line(const char* buffer, char* enhanced, int maxlen)
{
    /* Pattern: [info] Downloading N format(s): CODE1+CODE2+... or CODE1,CODE2,... */
    const char* p = strstr(buffer, "Downloading");
    if (!p) {
        strncpy(enhanced, buffer, maxlen-1);
        enhanced[maxlen-1] = '\0';
        return;
    }
    
    /* Find "format(s):" */
    const char* colon = strstr(buffer, "format(s):");
    if (!colon) {
        strncpy(enhanced, buffer, maxlen-1);
        enhanced[maxlen-1] = '\0';
        return;
    }
    
    /* Extract codes part after colon */
    const char* codes_start = colon + 10; /* skip "format(s):" */
    while (*codes_start == ' ' || *codes_start == '\t') codes_start++;
    
    /* Copy codes, stripping newline */
    char codes_buf[256] = {0};
    int i = 0;
    while (*codes_start && *codes_start != '\n' && *codes_start != '\r' && i < (int)sizeof(codes_buf)-1) {
        codes_buf[i++] = *codes_start++;
    }
    codes_buf[i] = '\0';
    
    /* Split by + or , */
    char* token = strtok(codes_buf, "+,");
    char desc_list[512] = {0};
    int first = 1;
    
    while (token) {
        /* Trim whitespace from token */
        while (*token == ' ' || *token == '\t') token++;
        char* t_end = token + strlen(token) - 1;
        while (t_end > token && (*t_end == ' ' || *t_end == '\t')) *t_end-- = '\0';
        
        const char* desc = get_format_description(token);
        if (desc) {
            if (!first) strncat(desc_list, "; ", sizeof(desc_list)-strlen(desc_list)-1);
            strncat(desc_list, desc, sizeof(desc_list)-strlen(desc_list)-1);
            first = 0;
        } else {
            if (!first) strncat(desc_list, "; ", sizeof(desc_list)-strlen(desc_list)-1);
            char buf[64];
            snprintf(buf, sizeof(buf), "format %s", token);
            strncat(desc_list, buf, sizeof(desc_list)-strlen(desc_list)-1);
            first = 0;
        }
        
        token = strtok(NULL, "+,");
    }
    
    if (desc_list[0]) {
        /* Build enhanced message */
        char prefix[128];
        /* Copy everything from start of line up to "Downloading" */
        int prefix_len = p - buffer;
        if (prefix_len > (int)sizeof(prefix)-1) prefix_len = sizeof(prefix)-1;
        memcpy(prefix, buffer, prefix_len);
        prefix[prefix_len] = '\0';
        /* Trim trailing spaces from prefix */
        char* p_end = prefix + strlen(prefix) - 1;
        while (p_end > prefix && (*p_end == ' ' || *p_end == '\t')) *p_end-- = '\0';
        
        snprintf(enhanced, maxlen, "%s: %s\n", prefix, desc_list);
    } else {
        strncpy(enhanced, buffer, maxlen-1);
    }
}

void parse_destination_line(const char* line, char* filename, int maxlen)
{
    const char* p = strstr(line, "Destination:");
    if (p) {
        p += 11;  /* Skip "Destination:" */
        while (*p == ' ' || *p == '\t') p++;
        
        /* Copy to output buffer, stripping newlines */
        int i = 0;
        while (*p && *p != '\n' && *p != '\r' && i < maxlen - 1) {
            filename[i++] = *p++;
        }
        filename[i] = '\0';
    } else {
        filename[0] = '\0';
    }
}

void extract_file_info(const char* line, char* size_str, int sizelen, char* eta_str, int etalen)
{
    /* Pattern: [download]   X% of  SIZE  at  SPEED  ETA TIME */
    /* Find "of" */
    const char* of = strstr(line, "of");
    if (of) {
        const char* p = of + 2;
        /* Skip spaces and capture size */
        while (*p == ' ' || *p == '\t') p++;
        int i = 0;
        while (*p && *p != ' ' && *p != '\t' && i < sizelen - 1) {
            size_str[i++] = *p++;
        }
        size_str[i] = '\0';
        
        /* Find ETA */
        const char* eta = strstr(line, "ETA");
        if (eta) {
            /* ETA is last token before ETA keyword */
            const char* q = eta - 1;
            while (q > line && *q == ' ') q--;
            int end = 0;
            while (q > line && !(*q == ' ' || *q == '\t')) {
                q--;
            }
            q++;  /* Start of ETA time */
            i = 0;
            while (q < eta && i < etalen - 1) {
                eta_str[i++] = *q++;
            }
            eta_str[i] = '\0';
        } else {
            eta_str[0] = '\0';
        }
    } else {
        size_str[0] = '\0';
        eta_str[0] = '\0';
    }
}

/* ================== QUEUE MANAGEMENT ================== */

void add_to_queue(const char* url)
{
    if (g_queueCount < MAX_URLS) {
        strncpy(g_queue[g_queueCount].url, url, TITLE_LEN - 1);
        strcpy(g_queue[g_queueCount].status, "Pending");
        g_queueCount++;
        
        char item[512];
        snprintf(item, sizeof(item), "[%d] %s - Pending", g_queueCount + 1, url);
        SendMessage(g_ctrl.hQueueList, LB_ADDSTRING, 0, (LPARAM)item);
    }
}

void update_queue_status(int index, const char* status)
{
    if (index >= 0 && index < g_queueCount) {
        strncpy(g_queue[index].status, status, sizeof(g_queue[index].status) - 1);
        
        char item[512];
        snprintf(item, sizeof(item), "[%d] %s - %s", 
                 index + 1, g_queue[index].url, status);
        SendMessage(g_ctrl.hQueueList, LB_DELETESTRING, (WPARAM)index, 0);
        SendMessage(g_ctrl.hQueueList, LB_INSERTSTRING, (WPARAM)index, (LPARAM)item);
    }
}

void clear_queue(void)
{
    g_queueCount = 0;
    g_currentIndex = -1;
    SendMessage(g_ctrl.hQueueList, LB_RESETCONTENT, 0, 0);
}

/* ================== THREAD COMMUNICATION ================== */

void set_status_text(const char* text)
{
    if (g_shutting_down) return;
    char* copy = _strdup(text);
    if (copy) {
        PostMessage(g_ctrl.hMainWindow, WM_UPDATE_STATUS, 0, (LPARAM)copy);
    }
}

void set_current_progress_range(int min, int max)
{
    PostMessage(g_ctrl.hCurrentProgressBar, PBM_SETRANGE, 0, MAKELPARAM(min, max));
}

void set_current_progress_pos(int pos)
{
    PostMessage(g_ctrl.hCurrentProgressBar, PBM_SETPOS, (WPARAM)pos, 0);
}

void set_overall_progress_range(int min, int max)
{
    PostMessage(g_ctrl.hOverallProgressBar, PBM_SETRANGE, 0, MAKELPARAM(min, max));
}

void set_overall_progress_pos(int pos)
{
    PostMessage(g_ctrl.hOverallProgressBar, PBM_SETPOS, (WPARAM)pos, 0);
}

void enable_download_controls(int enabled)
{
    SendMessage(g_ctrl.hInputUrl, WM_ENABLE, (WPARAM)enabled, 0);
    SendMessage(g_ctrl.hFormatCombo, WM_ENABLE, (WPARAM)enabled, 0);
    SendMessage(g_ctrl.hOutputPath, WM_ENABLE, (WPARAM)enabled, 0);
    SendMessage(g_ctrl.hBrowseButton, WM_ENABLE, (WPARAM)enabled, 0);
    SendMessage(g_ctrl.hClearButton, WM_ENABLE, (WPARAM)enabled, 0);
    EnableWindow(g_ctrl.hDownloadButton, enabled);
    EnableWindow(g_ctrl.hCancelButton, !enabled);
}

/* ================== DOWNLOAD WORKER ================== */

DWORD WINAPI WorkerThread(LPVOID param)
{
    char* url = (char*)param;
    g_downloadInProgress = 1;
    g_cancelRequested = 0;
    g_currentVideoIndex = -1;
    g_currentVideoCompleted = 0;
    g_highestVideoIndex = 0;
    g_totalVideos = 1;
    
    start_log_session();
    
    set_status_text("Checking for playlist...");
    set_current_progress_range(0, 1000);
    set_current_progress_pos(0);
    set_overall_progress_range(0, 1000);
    set_overall_progress_pos(0);
    
    /* Detect if URL is a playlist and get video count */
    if (is_playlist(url)) {
        g_totalVideos = get_playlist_video_count(url);
        if (g_totalVideos > 1) {
            char status[128];
            snprintf(status, sizeof(status), "Playlist detected: %d videos", g_totalVideos);
            set_status_text(status);
        }
    } else {
        g_totalVideos = 1;
        g_prevVideoBase[0] = '\0';
    }
    
    int isPlaylist = (is_playlist(url) && g_totalVideos > 1);
    
    char cmd[CMD_LEN];
    char format[16] = "mp3";
    
    GetWindowText(g_ctrl.hFormatCombo, format, sizeof(format));
    build_ytdlp_command(url, format, g_outputDir, cmd, sizeof(cmd), isPlaylist);
    
    log_msg("=== Starting Download Task ===\n");
    log_msg("URL: %s\n", url);
    log_msg("Format: %s\n", format);
    log_msg("Output: %s\n", g_outputDir);
    if (g_totalVideos > 1) {
        log_msg("Videos: %d (playlist)\n", g_totalVideos);
    } else {
        log_msg("Videos: 1 (single)\n");
    }
    log_msg("=================================\n\n");
    
    FILE* fp = popen_hidden(cmd);
    if (!fp) {
        log_error("Failed to start yt-dlp. Make sure yt-dlp.exe is in the path.\n");
        set_status_text("Error: Failed to start yt-dlp");
        end_log_session();
        g_downloadInProgress = 0;
        enable_download_controls(1);
        PostMessage(g_ctrl.hCurrentProgressBar, PBM_SETPOS, 0, 0);
        PostMessage(g_ctrl.hOverallProgressBar, PBM_SETPOS, 0, 0);
        free(url);
        return 1;
    }
    
    /* Disable buffering for real-time output */
    setvbuf(fp, NULL, _IONBF, 0);
    
    char buffer[512];
    int currentProgress = 0;
    int prevProgress = 0;
    DWORD startTime = GetTickCount();
    
    while (fgets(buffer, sizeof(buffer), fp)) {
        if (g_cancelRequested) {
            log_warn("Download cancelled by user\n");
            pclose_hidden(fp);
            set_status_text("Download cancelled");
            end_log_session();
            g_downloadInProgress = 0;
            enable_download_controls(1);
            PostMessage(g_ctrl.hCurrentProgressBar, PBM_SETPOS, 0, 0);
            PostMessage(g_ctrl.hOverallProgressBar, PBM_SETPOS, 0, 0);
            free(url);
            return 0;
        }
        
        /* Detect new file download start by looking for Destination line */
        if (strstr(buffer, "Destination:")) {
            /* Extract and store filename first */
            parse_destination_line(buffer, g_currentFilename, sizeof(g_currentFilename));
            
            /* Compute base name (without path and extension) */
            char tempBase[PATH_LEN];
            strncpy(tempBase, g_currentFilename, sizeof(tempBase)-1);
            tempBase[sizeof(tempBase)-1] = '\0';
            char* bs = strrchr(tempBase, '\\');
            if (bs) bs++; else bs = tempBase;
            char* dot = strrchr(bs, '.');
            if (dot) *dot = '\0';
            
            /* Determine if this is a new video or same video with different format */
            if (g_prevVideoBase[0] == '\0' || strcmp(bs, g_prevVideoBase) != 0) {
                /* New video */
                g_currentVideoIndex++;
                g_currentVideoCompleted = 0;
                if (g_currentVideoIndex > g_highestVideoIndex) {
                    g_highestVideoIndex = g_currentVideoIndex;
                }
                /* Update previous base */
                strncpy(g_prevVideoBase, bs, sizeof(g_prevVideoBase)-1);
                g_prevVideoBase[sizeof(g_prevVideoBase)-1] = '\0';
            } else {
                /* Same video, different format */
                g_currentVideoCompleted = 0;
                /* Do not increment g_currentVideoIndex */
            }
            
            currentProgress = 0;
            prevProgress = -1;
            
            /* Reset current progress bar */
            set_current_progress_pos(0);
            
            /* Log detailed start message */
            char fname_display[PATH_LEN] = {0};
            strncpy(fname_display, g_currentFilename, sizeof(fname_display) - 1);
            /* Strip path, show just filename */
            char* basename = strrchr(fname_display, '\\');
            if (basename) basename++;
            else basename = fname_display;
            
            log_msg("\n--- Downloading [%d/%d]: %s ---\n", 
                    g_currentVideoIndex + 1, g_totalVideos, basename);
            log_info(basename);
            
            update_queue_status(g_currentVideoIndex, "Downloading");
        }
        
        /* Show thumbnail info when available */
        if (strstr(buffer, "[info]") || strstr(buffer, "Downloading webpage")) {
            log_raw(buffer);
        }
        
        /* Show extractor info */
        if (strstr(buffer, "Extracting") || strstr(buffer, " youtube")) {
            log_raw(buffer);
        }
        
        /* Enhance format info lines */
        if (strstr(buffer, "[info]") && strstr(buffer, "Downloading")) {
            char enhanced[512];
            enhance_format_info_line(buffer, enhanced, sizeof(enhanced));
            log_raw(enhanced);
        }
        
        /* Show fragment info */
        if (strstr(buffer, "[fragment]")) {
            log_raw(buffer);
        }
        
        /* Update progress with detailed info */
        if (strstr(buffer, "[download]")) {
            /* Only process lines containing a percentage sign */
            char* pct = strstr(buffer, "%");
            if (pct) {
                /* Find the start of the numeric value before % */
                char* p = pct - 1;
                while (p >= buffer && ( (*p >= '0' && *p <= '9') || *p == '.' )) {
                    p--;
                }
                p++;  /* p now points to first character of the number */
                
                int len = pct - p;
                double val = 0.0;
                if (len > 0 && len < 32) {
                    char numbuf[32];
                    memcpy(numbuf, p, len);
                    numbuf[len] = '\0';
                    val = atof(numbuf);
                    if (val > 100.0) val = 100.0;
                }
                
                /* Extract file size and ETA from buffer */
                char size_str[32] = {0};
                char eta_str[16] = {0};
                extract_file_info(buffer, size_str, sizeof(size_str), eta_str, sizeof(eta_str));
                
                /* Scale to 0-1000 for smoother progress bar */
                int scaledProgress = (int)(val * 10.0 + 0.5);
                if (scaledProgress > 1000) scaledProgress = 1000;
                
                if (scaledProgress >= 0) {
                    currentProgress = scaledProgress;
                    if (currentProgress != prevProgress) {
                        set_current_progress_pos(currentProgress);
                        
                        /* Update overall progress: only when video starts or completes */
                        
                        /* Build detailed status */
                        char status[256];
                        if (g_totalVideos > 1) {
                            if (size_str[0] && eta_str[0]) {
                                snprintf(status, sizeof(status), "Video %d/%d: %d%% (%s) ETA %s", 
                                         g_currentVideoIndex + 1, g_totalVideos, (int)val, size_str, eta_str);
                            } else if (size_str[0]) {
                                snprintf(status, sizeof(status), "Video %d/%d: %d%% (%s)", 
                                         g_currentVideoIndex + 1, g_totalVideos, (int)val, size_str);
                            } else {
                                snprintf(status, sizeof(status), "Video %d/%d: %d%%", 
                                         g_currentVideoIndex + 1, g_totalVideos, (int)val);
                            }
                        } else {
                            if (size_str[0] && eta_str[0]) {
                                snprintf(status, sizeof(status), "Downloading... %d%% (%s) ETA %s", 
                                         (int)val, size_str, eta_str);
                            } else if (size_str[0]) {
                                snprintf(status, sizeof(status), "Downloading... %d%% (%s)", 
                                         (int)val, size_str);
                            } else {
                                snprintf(status, sizeof(status), "Downloading... %d%%", (int)val);
                            }
                        }
                        set_status_text(status);
                        
                        prevProgress = currentProgress;
                    }
                }
                
                /* Check for completion (100%) */
                if (val >= 99.5 && !g_currentVideoCompleted) {
                    g_currentVideoCompleted = 1;
                    char* base = strrchr(g_currentFilename, '\\');
                    if (base) base++;
                    else base = g_currentFilename;
                    log_msg("[%d/%d] Completed: %s\n", g_currentVideoIndex + 1, g_totalVideos, base);
                    update_queue_status(g_currentVideoIndex, "Completed");

                    /* Display completed filename in Output pane */
                    char completed_msg[PATH_LEN + 32];
                    snprintf(completed_msg, sizeof(completed_msg), "[DONE] %s", base);
                    gui_output(completed_msg);
                    if (g_totalVideos > 1) {
                        int overallProgress = ((g_currentVideoIndex + 1) * 1000) / g_totalVideos;
                        if (overallProgress > 1000) overallProgress = 1000;
                        set_overall_progress_pos(overallProgress);
                    } else {
                        set_overall_progress_pos(1000);
                    }
                }
            }
        }
    }
    
    pclose_hidden(fp);
    
    DWORD elapsed = GetTickCount() - startTime;
    int seconds = elapsed / 1000;
    int minutes = seconds / 60;
    seconds = seconds % 60;
    
    /* Ensure progress bars show complete */
    set_current_progress_pos(1000);
    set_overall_progress_pos(1000);
    
    /* Get basename for final summary */
    char* base = strrchr(g_currentFilename, '\\');
    if (base) base++;
    else base = g_currentFilename;
    
    log_msg("\n========================================\n");
    log_msg("Download Complete!\n");
    log_msg("----------------------------------------\n");
    log_msg("File: %s\n", base);
    if (g_totalVideos > 1) {
        log_msg("Progress: %d/%d videos\n", g_currentVideoIndex + 1, g_totalVideos);
    }
    log_msg("Time: %dm %ds\n", minutes, seconds);
    log_msg("Output: %s\n", g_outputDir);
    log_msg("========================================\n");
    
    /* Create ZIP archive */
    char zipname[PATH_LEN];
    char* last_bslash = strrchr(g_outputDir, '\\');
    char folder_name[64] = "downloads";
    if (last_bslash) {
        strncpy(folder_name, last_bslash + 1, sizeof(folder_name) - 1);
        folder_name[sizeof(folder_name) - 1] = '\0';
    }
    char base_dir[PATH_LEN];
    get_default_output_dir(base_dir, sizeof(base_dir));
    snprintf(zipname, sizeof(zipname), "%s\\%s.zip", base_dir, folder_name);
    log_info("Creating archive...");
    int zip_ret = create_zip_archive(zipname, g_outputDir, "*");
    if (zip_ret == 0) {
        log_success(zipname);
    } else {
        log_warn("Archive creation skipped (no files or error)\n");
    }
    
    set_status_text("Ready.");
    
    /* Clear progress bars */
    set_current_progress_pos(0);
    set_overall_progress_pos(0);
    
    /* Update queue status for all items */
    for (int i = 0; i < g_queueCount; i++) {
        if (strcmp(g_queue[i].status, "Completed") != 0) {
            update_queue_status(i, "Download complete");
        }
    }
    
    end_log_session();
    
    g_downloadInProgress = 0;
    enable_download_controls(1);
    
    free(url);
    return 0;
}

/* ================== GUI HANDLERS ================== */

void OnBrowseOutputDir(void)
{
    char path[PATH_LEN];
    GetWindowText(g_ctrl.hOutputPath, path, sizeof(path));
    
    BROWSEINFO bi = {0};
    bi.lpszTitle = "Select Output Directory";
    bi.pszDisplayName = path;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    
    LPITEMIDLIST pidl = SHBrowseForFolder(&bi);
    if (pidl != NULL) {
        if (SHGetPathFromIDList(pidl, path)) {
            SetWindowText(g_ctrl.hOutputPath, path);
            strncpy(g_outputDir, path, PATH_LEN - 1);
        }
        CoTaskMemFree(pidl);
    }
}

void OnDownload(void)
{
    char url[PATH_LEN];
    GetWindowText(g_ctrl.hInputUrl, url, sizeof(url));
    
    if (strlen(url) == 0) {
        MessageBox(NULL, "Please enter a YouTube URL", "Error", MB_OK | MB_ICONERROR);
        return;
    }
    
    /* Validate URL format */
    if (strstr(url, "youtube.com") == NULL && strstr(url, "youtu.be") == NULL) {
        MessageBox(NULL, "Please enter a valid YouTube URL", "Error", MB_OK | MB_ICONERROR);
        return;
    }
    
    /* Get output directory */
    GetWindowText(g_ctrl.hOutputPath, g_outputDir, sizeof(g_outputDir));
    if (strlen(g_outputDir) == 0) {
        get_default_output_dir(g_outputDir, sizeof(g_outputDir));
    }
    
    char format[16];
    GetWindowText(g_ctrl.hFormatCombo, format, sizeof(format));
    
    /* Create session directory for organized downloads */
    create_session_dir(url, format, g_outputDir, sizeof(g_outputDir));
    SetWindowText(g_ctrl.hOutputPath, g_outputDir);
    
    /* Disable controls while downloading */
    enable_download_controls(0);
    
    /* Create output directory if it doesn't exist */
    CreateDirectory(g_outputDir, NULL);
    
    /* Clear output list */
    SendMessage(g_ctrl.hOutputList, LB_RESETCONTENT, 0, 0);
    
    /* Reset progress bars */
    g_totalVideos = 1;
    g_currentVideoIndex = 0;
    g_currentVideoCompleted = 0;
    g_highestVideoIndex = 0;
    set_current_progress_pos(0);
    set_overall_progress_pos(0);
    
    /* Add to queue */
    add_to_queue(url);
    
    /* Start worker thread */
    char* urlCopy = _strdup(url);
    g_hWorkerThread = CreateThread(NULL, 0, WorkerThread, urlCopy, 0, NULL);
    
    set_status_text("Working...");
}

void OnCancel(void)
{
    if (g_downloadInProgress && g_hWorkerThread) {
        g_cancelRequested = 1;
        set_status_text("Cancelling download...");
    }
}

void OnClear(void)
{
    SendMessage(g_ctrl.hOutputList, LB_RESETCONTENT, 0, 0);
    set_status_text("Ready.");
    set_current_progress_pos(0);
    set_overall_progress_pos(0);
    
    SetWindowText(g_ctrl.hInputUrl, "");
    SendMessage(g_ctrl.hFormatCombo, CB_SETCURSEL, 0, 0);
    get_default_output_dir(g_outputDir, sizeof(g_outputDir));
    SetWindowText(g_ctrl.hOutputPath, g_outputDir);
    
    EnableWindow(g_ctrl.hDownloadButton, TRUE);
    EnableWindow(g_ctrl.hCancelButton, FALSE);
    EnableWindow(g_ctrl.hInputUrl, TRUE);
    EnableWindow(g_ctrl.hOutputPath, TRUE);
    EnableWindow(g_ctrl.hFormatCombo, TRUE);
    EnableWindow(g_ctrl.hBrowseButton, TRUE);
    g_downloadInProgress = 0;
}

void OnExit(void)
{
    if (g_downloadInProgress) {
        g_cancelRequested = 1;
        Sleep(100);
    }
    
    if (g_hWorkerThread) {
        WaitForSingleObject(g_hWorkerThread, 5000);
        CloseHandle(g_hWorkerThread);
    }
    
    end_log_session();
    
    PostQuitMessage(0);
}

/* ================== WINDOW PROCEDURE ================== */

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        /* Initialize Common Controls */
        INITCOMMONCONTROLSEX icc;
        icc.dwSize = sizeof(icc);
        icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_BAR_CLASSES;
        InitCommonControlsEx(&icc);
        
        /* Fonts */
        HFONT hFont = CreateFont(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                                 DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
        
        HFONT hBoldFont = CreateFont(14, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                     CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                                     DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
        
        /* URL Input Section */
        g_ctrl.hUrlLabel = CreateWindow("STATIC", "YouTube URL:", WS_VISIBLE | WS_CHILD,
                     10, 10, 95, 18, hwnd, NULL, g_hInstance, NULL);
        
        g_ctrl.hInputUrl = CreateWindow("EDIT", "", 
            WS_VISIBLE | WS_CHILD | WS_BORDER | ES_AUTOHSCROLL,
            105, 8, 310, 22, hwnd, (HMENU)ID_INPUT_URL, g_hInstance, NULL);
        SendMessage(g_ctrl.hInputUrl, WM_SETFONT, (WPARAM)hFont, TRUE);
        
        /* Format Selection */
        g_ctrl.hFormatLabel = CreateWindow("STATIC", "Format:", WS_VISIBLE | WS_CHILD,
                     420, 10, 45, 18, hwnd, NULL, g_hInstance, NULL);
        
        g_ctrl.hFormatCombo = CreateWindow("COMBOBOX", "",
            WS_VISIBLE | WS_CHILD | WS_BORDER | CBS_DROPDOWNLIST | CBS_HASSTRINGS,
            468, 8, 65, 200, hwnd, (HMENU)ID_FORMAT_COMBO, g_hInstance, NULL);
        SendMessage(g_ctrl.hFormatCombo, CB_ADDSTRING, 0, (LPARAM)"mp3");
        SendMessage(g_ctrl.hFormatCombo, CB_ADDSTRING, 0, (LPARAM)"mp4");
        SendMessage(g_ctrl.hFormatCombo, CB_SETCURSEL, 0, 0);
        SendMessage(g_ctrl.hFormatCombo, WM_SETFONT, (WPARAM)hFont, TRUE);
        
        /* Action Buttons Row 1 */
        g_ctrl.hDownloadButton = CreateWindow("BUTTON", "Download",
            WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
            538, 8, 75, 22, hwnd, (HMENU)ID_DOWNLOAD_BUTTON, g_hInstance, NULL);
        SendMessage(g_ctrl.hDownloadButton, WM_SETFONT, (WPARAM)hBoldFont, TRUE);
        
        g_ctrl.hCancelButton = CreateWindow("BUTTON", "Cancel",
            WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
            618, 8, 65, 22, hwnd, (HMENU)ID_CANCEL_BUTTON, g_hInstance, NULL);
        SendMessage(g_ctrl.hCancelButton, WM_SETFONT, (WPARAM)hFont, TRUE);
        EnableWindow(g_ctrl.hCancelButton, FALSE);
        
        g_ctrl.hClearButton = CreateWindow("BUTTON", "Clear",
            WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
            688, 8, 65, 22, hwnd, (HMENU)ID_CLEAR_BUTTON, g_hInstance, NULL);
        SendMessage(g_ctrl.hClearButton, WM_SETFONT, (WPARAM)hFont, TRUE);
        
        /* Output Directory Section */
        g_ctrl.hOutputLabel = CreateWindow("STATIC", "Output:", WS_VISIBLE | WS_CHILD,
                     10, 38, 90, 18, hwnd, NULL, g_hInstance, NULL);
        
        g_ctrl.hOutputPath = CreateWindow("EDIT", "",
            WS_VISIBLE | WS_CHILD | WS_BORDER | ES_AUTOHSCROLL,
            105, 36, 320, 22, hwnd, (HMENU)ID_OUTPUT_PATH, g_hInstance, NULL);
        SendMessage(g_ctrl.hOutputPath, WM_SETFONT, (WPARAM)hFont, TRUE);
        
        g_ctrl.hBrowseButton = CreateWindow("BUTTON", "Browse...",
            WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
            430, 36, 68, 22, hwnd, (HMENU)ID_BROWSE_BUTTON, g_hInstance, NULL);
        SendMessage(g_ctrl.hBrowseButton, WM_SETFONT, (WPARAM)hFont, TRUE);
        
        /* Current Progress Section */
        g_ctrl.hCurrentLabel = CreateWindow("STATIC", "Current:", WS_VISIBLE | WS_CHILD,
                     10, 66, 50, 18, hwnd, NULL, g_hInstance, NULL);
        
        g_ctrl.hCurrentProgressBar = CreateWindow(PROGRESS_CLASS, "",
            WS_VISIBLE | WS_CHILD,
            65, 66, 290, 16, hwnd, (HMENU)ID_PROGRESS_BAR, g_hInstance, NULL);
        SendMessage(g_ctrl.hCurrentProgressBar, PBM_SETRANGE, 0, MAKELPARAM(0, 1000));
        SendMessage(g_ctrl.hCurrentProgressBar, PBM_SETPOS, 0, 0);
        
        /* Overall Progress Section */
        g_ctrl.hOverallLabel = CreateWindow("STATIC", "Overall:", WS_VISIBLE | WS_CHILD,
                     10, 88, 50, 18, hwnd, NULL, g_hInstance, NULL);
        
        g_ctrl.hOverallProgressBar = CreateWindow(PROGRESS_CLASS, "",
            WS_VISIBLE | WS_CHILD,
            65, 88, 290, 16, hwnd, (HMENU)ID_OVERALL_PROGRESS_BAR, g_hInstance, NULL);
        SendMessage(g_ctrl.hOverallProgressBar, PBM_SETRANGE, 0, MAKELPARAM(0, 1000));
        SendMessage(g_ctrl.hOverallProgressBar, PBM_SETPOS, 0, 0);
        
        /* Status Bar */
        g_ctrl.hStatusBar = CreateWindow("STATIC", "Ready.",
            WS_VISIBLE | WS_CHILD | SS_SUNKEN | SS_LEFT,
            0, 440, 755, 20, hwnd, (HMENU)ID_STATUS_BAR, g_hInstance, NULL);
        SendMessage(g_ctrl.hStatusBar, WM_SETFONT, (WPARAM)hFont, TRUE);
        
        /* Output Section Label */
        g_ctrl.hOutputLogLabel = CreateWindow("STATIC", "Output Log:", WS_VISIBLE | WS_CHILD,
                     10, 110, 70, 18, hwnd, NULL, g_hInstance, NULL);
        
        /* Output List */
        g_ctrl.hOutputList = CreateWindow("LISTBOX", "",
            WS_VISIBLE | WS_CHILD | WS_BORDER | WS_VSCROLL | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | WS_HSCROLL,
            10, 133, 480, 278, hwnd, (HMENU)ID_OUTPUT_LIST, g_hInstance, NULL);
        SendMessage(g_ctrl.hOutputList, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessage(g_ctrl.hOutputList, LB_SETHORIZONTALEXTENT, 800, 0);
        
        /* Queue Section */
        g_ctrl.hQueueLabel = CreateWindow("STATIC", "Download Queue:", WS_VISIBLE | WS_CHILD,
                     498, 110, 100, 18, hwnd, NULL, g_hInstance, NULL);
        
        g_ctrl.hQueueList = CreateWindow("LISTBOX", "",
            WS_VISIBLE | WS_CHILD | WS_BORDER | WS_VSCROLL | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
            498, 133, 255, 278, hwnd, (HMENU)ID_QUEUE_LIST, g_hInstance, NULL);
        SendMessage(g_ctrl.hQueueList, WM_SETFONT, (WPARAM)hFont, TRUE);
        
        /* Set default output directory */
        get_default_output_dir(g_outputDir, sizeof(g_outputDir));
        SetWindowText(g_ctrl.hOutputPath, g_outputDir);
        
        /* Set output callback for GUI mode */
        g_output = gui_output;
        
        /* Display startup message in output pane */
        gui_output("=== YouTube Playlist Downloader 2 (GUI) ===");
        gui_output("Ready - Enter a YouTube URL to begin downloading");
        gui_output("----------------------------------------");
        
        break;
    }
    
    case WM_COMMAND:
    {
        WORD controlId = LOWORD(wParam);
        
        switch (controlId)
        {
        case ID_DOWNLOAD_BUTTON:
            OnDownload();
            break;
        case ID_CANCEL_BUTTON:
            OnCancel();
            break;
        case ID_CLEAR_BUTTON:
            OnClear();
            break;
        case ID_BROWSE_BUTTON:
            OnBrowseOutputDir();
            break;
        case ID_INPUT_URL:
            if (HIWORD(wParam) == EN_CHANGE) {
                /* URL changed - could update status */
            }
            break;
        }
        break;
    }
    
    case WM_APPEND_OUTPUT:
    {
        char* text = (char*)lParam;
        int index = (int)SendMessage(g_ctrl.hOutputList, LB_ADDSTRING, 0, (LPARAM)text);
        SendMessage(g_ctrl.hOutputList, LB_SETTOPINDEX, index, 0);
        free(text);
        break;
    }
    
    case WM_UPDATE_STATUS:
    {
        char* text = (char*)lParam;
        SetWindowText(g_ctrl.hStatusBar, text);
        free(text);
        break;
    }
    
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    {
        HDC hdc = (HDC)wParam;
        SetBkMode(hdc, TRANSPARENT);
        return (LRESULT)GetStockObject(WHITE_BRUSH);
    }
    
    case WM_DESTROY:
        g_shutting_down = 1;
        g_output = NULL;
        OnExit();
        break;
    
    case WM_CLOSE:
        g_shutting_down = 1;
        g_output = NULL;
        OnExit();
        break;
    
    case WM_SIZE:
    {
        int width = LOWORD(lParam);
        int height = HIWORD(lParam);
        
        /* Enforce minimum size */
        if (width < 770) width = 770;
        if (height < 470) height = 470;
        
        /* Handle minimize - just return early */
        if (wParam == SIZE_MINIMIZED) {
            break;
        }
        
        /* Margins */
        int marginX = 10;
        int marginY = 10;
        int gap = 5;
        
        /* Fixed Y positions to match WM_CREATE layout */
        int row1Y = 8;
        int row2Y = 36;
        int row3Y = 66;
        int row3bY = 88;
        int row4LabelY = 110;
        int row4Y = 133;
        
        /* Status bar at bottom */
        int statusH = 20;
        int statusY = height - statusH - gap;
        SetWindowPos(g_ctrl.hStatusBar, NULL, marginX, statusY, width - 2 * marginX, statusH, SWP_NOZORDER);
        
        /* List height - fills space between row4Y=133 and status bar */
        /* Gap between list bottom and status bar = 29px (same as default) */
        /* statusY(bar) - gap - row4Y = height-25-29-133 = height-187 */
        int listHeight = height - 187;
        if (listHeight < 100) listHeight = 100;
        
        /* Progress bar height */
        int progH = 16;
        int labelH = 18;
        
        /* Calculate input width - scales with window width */
        int inputW = 310;
        int extraW = width - 770;
        if (extraW > 0) {
            inputW = 310 + (extraW * 400 / 1000);
            if (inputW < 310) inputW = 310;
            if (inputW > 500) inputW = 500;
        }
        
        int outW = inputW;
        
        /* All controls in row 1 positioned relative to input width */
        int formatLabelX = 105 + inputW + 5; /* Gap of 5px after input field to match WM_CREATE (420-105-310=5) */
        int comboX = formatLabelX + 48;       /* Position after Format label */
        int comboW = 65;
        int btnX = comboX + comboW + 10;
        int cancelX = btnX + 75 + 5;
        int clearX = cancelX + 65 + 5;
        
        /* Ensure buttons fit within window */
        if (clearX + 65 > width - marginX) {
            clearX = width - marginX - 65;
            cancelX = clearX - 5 - 65;
            btnX = cancelX - 5 - 75;
            comboX = btnX - 10 - comboW;
            inputW = comboX - 105 - 10;
            if (inputW < 310) inputW = 310;
            outW = inputW;
            /* Recalculate Format label position */
            formatLabelX = 105 + inputW + 5;
            comboX = formatLabelX + 48;
        }
        
        /* Browse button positioned relative to output path width */
        int browseX = 105 + outW + 10;
        
        /* Progress bar widths - split evenly, scale with window width */
        int progGap = 15;
        int progW = (width - 65 - 2 * marginX - progGap) / 2;
        if (progW < 285) progW = 285;
        if (progW > 500) progW = 500;
        
        /* List widths - split evenly, with 8px gap (matches WM_CREATE: 498 - (10+480)) */
        int listGap = 8;
        int listWidth = (width - 2 * marginX - listGap) / 2;
        
        /* Row 1 labels - Format label moves with other controls */
        SetWindowPos(g_ctrl.hUrlLabel, NULL, 10, row1Y + 2, 90, labelH, SWP_NOZORDER);
        SetWindowPos(g_ctrl.hFormatLabel, NULL, formatLabelX, row1Y + 2, 45, labelH, SWP_NOZORDER);
        
        /* Row 1 controls */
        SetWindowPos(g_ctrl.hInputUrl, NULL, 105, row1Y, inputW, 22, SWP_NOZORDER);
        SetWindowPos(g_ctrl.hFormatCombo, NULL, comboX, row1Y, comboW, 200, SWP_NOZORDER);
        SetWindowPos(g_ctrl.hDownloadButton, NULL, btnX, row1Y, 75, 22, SWP_NOZORDER);
        SetWindowPos(g_ctrl.hCancelButton, NULL, cancelX, row1Y, 65, 22, SWP_NOZORDER);
        SetWindowPos(g_ctrl.hClearButton, NULL, clearX, row1Y, 65, 22, SWP_NOZORDER);
        
        /* Row 2 label */
        SetWindowPos(g_ctrl.hOutputLabel, NULL, 10, row2Y + 2, 90, labelH, SWP_NOZORDER);
        
        /* Row 2 controls */
        SetWindowPos(g_ctrl.hOutputPath, NULL, 105, row2Y, outW, 22, SWP_NOZORDER);
        SetWindowPos(g_ctrl.hBrowseButton, NULL, browseX, row2Y, 68, 22, SWP_NOZORDER);
        
        /* Row 3 labels */
        SetWindowPos(g_ctrl.hCurrentLabel, NULL, 10, row3Y + 2, 50, labelH, SWP_NOZORDER);
        SetWindowPos(g_ctrl.hOverallLabel, NULL, 10, row3bY + 2, 50, labelH, SWP_NOZORDER);
        
        /* Row 3 progress bars */
        SetWindowPos(g_ctrl.hCurrentProgressBar, NULL, 65, row3Y, progW, progH, SWP_NOZORDER);
        SetWindowPos(g_ctrl.hOverallProgressBar, NULL, 65, row3bY, progW, progH, SWP_NOZORDER);
        
        /* Row 4 labels */
        SetWindowPos(g_ctrl.hOutputLogLabel, NULL, marginX, row4LabelY, 70, labelH, SWP_NOZORDER);
        SetWindowPos(g_ctrl.hQueueLabel, NULL, marginX + listWidth + listGap, row4LabelY, 100, labelH, SWP_NOZORDER);
        
        /* Row 4 lists - expand in height with window */
        SetWindowPos(g_ctrl.hOutputList, NULL, marginX, row4Y, listWidth, listHeight, SWP_NOZORDER | SWP_SHOWWINDOW);
        SetWindowPos(g_ctrl.hQueueList, NULL, marginX + listWidth + listGap, row4Y, listWidth, listHeight, SWP_NOZORDER | SWP_SHOWWINDOW);
        
        break;
    }
    }
    
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

/* ================== MAIN ENTRY ================== */

int run_gui(HINSTANCE hInstance)
{
    g_hInstance = hInstance;
    
    const char CLASS_NAME[] = "YTDownloaderClass";
    
    WNDCLASS wc = {0};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(MAINICON));
    
    RegisterClass(&wc);
    
    /* Get screen dimensions */
    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    int screenHeight = GetSystemMetrics(SM_CYSCREEN);
    int windowWidth = 770;
    int windowHeight = 470;
    int x = (screenWidth - windowWidth) / 2;
    int y = (screenHeight - windowHeight) / 2;
    
    HICON hAppIcon = LoadIcon(hInstance, MAKEINTRESOURCE(MAINICON));
    HWND hwnd = CreateWindowEx(
        0,
        CLASS_NAME,
        "YouTube Playlist Downloader 2 (GUI)",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SIZEBOX,
        x, y, windowWidth, windowHeight,
        NULL, NULL, hInstance, hAppIcon
    );
    
    if (!hwnd) return 0;
    
    g_ctrl.hMainWindow = hwnd;
    
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    
    MSG msg = {0};
    while (GetMessage(&msg, NULL, 0, 0))
    {
        if (!IsDialogMessage(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }
    
    return 0;
}

/* ================== CLI MODE ================== */

typedef struct {
    char url[PATH_LEN];
    char format[16];
    char output[PATH_LEN];
} CliOptions;

int parse_cli_args(int argc, char* argv[], CliOptions* opts)
{
    memset(opts, 0, sizeof(CliOptions));
    strcpy(opts->format, "mp3");
    get_default_output_dir(opts->output, PATH_LEN);
    
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-u") == 0 && i + 1 < argc) {
            strncpy(opts->url, argv[i + 1], PATH_LEN - 1);
            i++;
        } else if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
            strncpy(opts->format, argv[i + 1], 15);
            i++;
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            strncpy(opts->output, argv[i + 1], PATH_LEN - 1);
            i++;
        } else if (argv[i][0] != '-') {
            /* Positional argument as URL */
            strncpy(opts->url, argv[i], PATH_LEN - 1);
        }
    }
    
    if (strlen(opts->url) == 0) {
        return 0;
    }
    
    return 1;
}

int run_cli(int argc, char* argv[])
{
    CliOptions opts;
    
    if (!parse_cli_args(argc, argv, &opts)) {
        printf("Usage: %s -u <url> [-f mp3|mp4] [-o output_dir]\n", argv[0]);
        printf("Example: %s -u \"https://youtube.com/watch?v=...\" -f mp3\n", argv[0]);
        return 1;
    }
    
    printf("YouTube Downloader - CLI Mode\n");
    printf("============================\n");
    printf("URL: %s\n", opts.url);
    printf("Format: %s\n", opts.format);
    
    /* Create session directory for organized downloads */
    create_session_dir(opts.url, opts.format, opts.output, sizeof(opts.output));
    printf("Output: %s\n\n", opts.output);
    
    /* Detect if playlist */
    int totalVideos = 1;
    int isPlaylist = 0;
    if (is_playlist(opts.url)) {
        totalVideos = get_playlist_video_count(opts.url);
        if (totalVideos > 1) {
            isPlaylist = 1;
            printf("Playlist detected: %d videos\n\n", totalVideos);
        }
    }
    
    /* Track per-video info */
    int currentVideoIndex = -1;
    char currentFilename[PATH_LEN] = {0};
    int prevProgressScaled = -1;
    
char cmd[CMD_LEN];
    build_ytdlp_command(opts.url, opts.format, opts.output, cmd, sizeof(cmd), isPlaylist);
    
    printf("Running command:\n%s\n\n", cmd);
    
    FILE* fp = popen_hidden(cmd);
    if (!fp) {
        printf("ERROR: Failed to start yt-dlp\n");
        return 1;
    }
    
    /* Disable buffering for real-time output */
    setvbuf(fp, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    
    char buffer[512];
    char currentTitle[TITLE_LEN] = {0};
    const char spinner_chars[] = "-\\|/";
    int spinner_idx = 0;
    int last_percent = -1;
    char prevBase[PATH_LEN] = {0};
    
    while (fgets(buffer, sizeof(buffer), fp)) {
        /* Detect new file download start */
        if (strstr(buffer, "Destination:")) {
            /* Extract and store filename */
            parse_destination_line(buffer, currentFilename, sizeof(currentFilename));
            
            /* Compute base name (without path and extension) */
            char tempBase[PATH_LEN];
            strncpy(tempBase, currentFilename, sizeof(tempBase)-1);
            tempBase[sizeof(tempBase)-1] = '\0';
            char* bs = strrchr(tempBase, '\\');
            if (bs) bs++; else bs = tempBase;
            char* dot = strrchr(bs, '.');
            if (dot) *dot = '\0';
            
            /* Determine if this is a new video or same video with different format */
            if (prevBase[0] == '\0' || strcmp(bs, prevBase) != 0) {
                currentVideoIndex++;
                strncpy(prevBase, bs, sizeof(prevBase)-1);
                prevBase[sizeof(prevBase)-1] = '\0';
            }
            // else same video, don't increment
            
            prevProgressScaled = -1;
            last_percent = -1;
            spinner_idx = 0;
            
            /* Extract title for progress display */
            char* basename = strrchr(currentFilename, '\\');
            if (basename) {
                strncpy(currentTitle, basename + 1, TITLE_LEN - 1);
                char* dot = strrchr(currentTitle, '.');
                if (dot) *dot = '\0';
            } else {
                strncpy(currentTitle, currentFilename, TITLE_LEN - 1);
            }
            
            /* Print header for this video */
            printf("\n========================================\n");
            printf("Downloading video %d of %d\n", currentVideoIndex + 1, totalVideos);
            printf("File: %s\n", currentFilename);
            printf("----------------------------------------\n");
            fflush(stdout);
        }
        
        /* Enhance format info lines */
        if (strstr(buffer, "[info]") && strstr(buffer, "Downloading")) {
            char enhanced[512];
            enhance_format_info_line(buffer, enhanced, sizeof(enhanced));
            printf("%s", enhanced);
            fflush(stdout);
        }
        
        /* Parse progress info and update display */
        if (strstr(buffer, "[download]")) {
            char* pct = strstr(buffer, "%");
            if (pct) {
                /* Extract numeric value before % */
                char* p = pct - 1;
                while (p >= buffer && ( (*p >= '0' && *p <= '9') || *p == '.' )) {
                    p--;
                }
                p++;
                
                int len = pct - p;
                double val = 0.0;
                if (len > 0 && len < 32) {
                    char numbuf[32];
                    memcpy(numbuf, p, len);
                    numbuf[len] = '\0';
                    val = atof(numbuf);
                    if (val > 100.0) val = 100.0;
                }
                
                int percent = (int)val;
                
                /* Update progress display periodically */
                if (percent != last_percent && percent % 5 == 0) {
                    display_progress(currentVideoIndex, totalVideos, currentTitle, percent, spinner_chars[spinner_idx]);
                    spinner_idx = (spinner_idx + 1) % 4;
                    last_percent = percent;
                }
                
                /* Detect completion (crossed 100%) */
                if (val >= 99.5 && prevProgressScaled < 1000) {
                    display_progress(currentVideoIndex, totalVideos, currentTitle, 100, '*');
                    printf("\n>>> Completed: %s\n", currentTitle);
                    fflush(stdout);
                }
                
                prevProgressScaled = (int)(val * 10.0 + 0.5);
            }
        }
    }
    
    /* Print final newline after progress */
    printf("\n");
    
    pclose_hidden(fp);
    
    /* Ensure final completion message for last video if not triggered */
    if (currentVideoIndex >= 0 && prevProgressScaled < 1000) {
        char* base = strrchr(currentFilename, '\\');
        if (base) base++;
        else base = currentFilename;
        printf("\n>>> Completed: %s\n", base);
        fflush(stdout);
    }
    
    printf("\n\n========================================\n");
    printf("All downloads completed!\n");
    if (isPlaylist) {
        printf("Videos downloaded: %d/%d\n", currentVideoIndex + 1, totalVideos);
    } else {
        printf("Video downloaded successfully\n");
    }
    printf("Files saved to: %s\n", opts.output);
    
    /* Create ZIP archive */
    char zipname[PATH_LEN];
    char* last_bslash = strrchr(opts.output, '\\');
    char folder_name[64] = "downloads";
    if (last_bslash) {
        strncpy(folder_name, last_bslash + 1, sizeof(folder_name) - 1);
        folder_name[sizeof(folder_name) - 1] = '\0';
    }
    char base_dir[PATH_LEN];
    get_default_output_dir(base_dir, sizeof(base_dir));
    snprintf(zipname, sizeof(zipname), "%s\\%s.zip", base_dir, folder_name);
    printf("Creating archive: %s\n", zipname);
    int zip_ret = create_zip_archive(zipname, opts.output, "*");
    if (zip_ret == 0) {
        printf("Archive created: %s\n", zipname);
    }
    printf("========================================\n");
    
    return 0;
}

/* ================== MAIN ================== */

int main(int argc, char* argv[])
{
    /* Check if CLI arguments provided */
    if (argc > 1) {
        return run_cli(argc, argv);
    }
    
    /* Otherwise run GUI */
    return run_gui(GetModuleHandle(NULL));
}