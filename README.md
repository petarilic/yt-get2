# YouTube Downloader

A Windows application for downloading YouTube videos and playlists with a polished GUI and CLI support.

## Features

- **Polished Modern GUI** with intuitive layout and resizable window
- **Progress tracking** with visual progress bars (current and overall) and status updates
- **Format selection**: MP3 (audio) or MP4 (video)
- **Custom output directory** with folder browser dialog
- **Download queue** management with status tracking
- **Cancel/Stop** functionality for active downloads
- **Real-time output log** with scrollable listbox view
- **Playlist detection** with video count display
- **Session directories** for organized downloads (timestamped folders)
- **ZIP archive creation** after download completion
- **Logging** to log.txt file for debugging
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
4. **Download** - Start the download (creates session folder)
5. **Cancel** - Stop current download
6. **Clear** - Reset form and clear the output log
7. **Queue** - Shows pending/completed downloads in right panel
8. **Current Progress** - Progress bar for current video
9. **Overall Progress** - Progress bar for entire playlist
10. **Output Log** - Scrollable log of download activity
11. **Status Bar** - Current status at bottom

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

1. **Parse input** - Validates YouTube URL (youtube.com/youtu.be)
2. **Playlist detection** - Checks for `list=` parameter and counts videos
3. **Build yt-dlp command** - Configures output template and format options
4. **Session directory** - Creates timestamped folder (e.g., `20240420_123045_playlist_mp3`)
5. **Execute download** - Runs yt-dlp hidden (no console window) with real-time output streaming
6. **Progress tracking** - Parses yt-dlp output for percentage, ETA, and file size
7. **Completion** - Shows final status, creates ZIP archive of downloaded files
8. **Logging** - Writes activity to log.txt for debugging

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
- MP3 conversion requires ffmpeg for audio extraction
- The application runs downloads in hidden console mode (no popup windows)
- The application creates session directories with timestamped names
- After each download, a ZIP archive is created containing the downloaded files
- A log.txt file is created for debugging purposes
- CLI mode returns exit code 0 on success, 1 on error

---
_Originally based on yt-get project - completely refactored with polished GUI_