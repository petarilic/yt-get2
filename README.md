# YouTube Downloader

A Windows application for downloading YouTube videos and playlists with a polished GUI and CLI support.

## Features

- **Polished Modern GUI** with intuitive layout
- **Progress tracking** with visual progress bar and status updates
- **Format selection**: MP3 (audio) or MP4 (video)
- **Custom output directory** with browser
- **Download queue** management
- **Cancel/Stop** functionality
- **Real-time output log** with scrollable view
- **CLI mode** for scripting/automation

## Usage

### GUI Mode (Default)

Simply run `yt-get2.exe` without arguments to launch the graphical interface:

```
yt-get2.exe
```

**GUI Controls:**

1. **YouTube URL** - Enter a video or playlist URL
2. **Format** - Choose MP3 (audio) or MP4 (video)
3. **Output** - Select destination directory (click Browse)
4. **Download** - Start the download
5. **Cancel** - Stop current download
6. **Clear** - Clear the output log
7. **Queue** - Shows pending/completed downloads
8. **Progress Bar** - Shows download progress
9. **Status Bar** - Current status at bottom

**URL Validation:** The app accepts YouTube URLs from:
- `youtube.com/watch?v=...`
- `youtu.be/...`
- `youtube.com/playlist?list=...`

### CLI Mode

```
yt-get2.exe [options]
```

**Arguments:**

| Argument | Description | Required |
|----------|-------------|----------|
| `-u <url>` | YouTube video or playlist URL | Yes (unless URL as positional) |
| `-f <mp3\|mp4>` | Output format: `mp3` (audio) or `mp4` (video) | No (default: mp3) |
| `-o <directory>`| Output directory path | No (default: .\Downloads) |
| `<url>` | Positional URL argument | Alternative to `-u` |

**CLI Examples:**

```bash
# Download single video as MP3
yt-get2.exe -u "https://www.youtube.com/watch?v=dQw4w9WgXcQ"

# Download playlist as MP3 to custom folder
yt-get2.exe -u "https://www.youtube.com/playlist?list=PL..." -f mp3 -o C:\Music

# Download video as MP4
yt-get2.exe -u "https://youtu.be/..." -f mp4

# Using positional URL
yt-get2.exe "https://youtube.com/watch?v=..." -f mp3
```

## Requirements

- **yt-dlp** - Download engine ([github.com/yt-dlp/yt-dlp](https://github.com/yt-dlp/yt-dlp))
- **ffmpeg** - Audio/video conversion (for MP3 extraction)
- **Windows** - Tested on Windows 10/11

Both `yt-dlp.exe` and `ffmpeg.exe` should be either:
- In the same directory as `yt-get2.exe`, OR
- In your system PATH

## How It Works

1. **Parse input** - Validates YouTube URL and determines format
2. **Build yt-dlp command** - Configures output template and format options
3. **Execute download** - Runs yt-dlp with real-time output streaming
4. **Progress tracking** - Parses yt-dlp output for percentage updates
5. **Completion** - Shows final status and output location

## Compilation

**Using the provided batch file:**

```batch
compile.bat
```

**Manual compilation (MinGW-w64/GCC):**

```bash
gcc -o yt-get2.exe main2.c -std=c99 -static -lcomctl32 -lgdi32 -luser32 -lshell32 -lole32
```

**Dependencies:**
- GCC with Windows headers (MinGW-w64)
- Windows SDK headers

## Notes

- Download progress percentages are parsed from yt-dlp output
- MP3 conversion requires ffmpeg
- The application runs in the foreground; closing cancels active downloads
- CLI mode returns exit code 0 on success, 1 on error

---
_Originally based on yt-get project - completely refactored with polished GUI_