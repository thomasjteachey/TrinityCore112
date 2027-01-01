// The Mados client's hidden YouTube player on its own: see test_video_player.py.
#include "WoW/Source/WorldClient/VideoPlayer.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <string>

static int s_failed;
static void Check(bool good, const char* what) {
    printf("%s %s\n", good ? "ok  " : "FAIL", what);
    s_failed += !good;
}

static void Save(const char* path, const std::vector<uint32_t>& pixels) {
    BITMAPFILEHEADER file = { 0x4D42, 0, 0, 0, 54 };
    BITMAPINFOHEADER info = { 40, LONG(VideoPlayer::WIDTH), -LONG(VideoPlayer::HEIGHT), 1, 32 };
    if (FILE* f = fopen(path, "wb")) {
        fwrite(&file, sizeof(file), 1, f);
        fwrite(&info, sizeof(info), 1, f);
        fwrite(pixels.data(), 4, VideoPlayer::WIDTH * VideoPlayer::HEIGHT, f);
        fclose(f);
    }
}

static void Ids() {
    const char* good[] = { "jNQXAC9IVRw", " https://www.youtube.com/watch?v=jNQXAC9IVRw ", "youtu.be/jNQXAC9IVRw?t=3", "https://youtu.be/jNQXAC9IVRw",
        "https://m.youtube.com/watch?feature=x&v=jNQXAC9IVRw&t=1s", "https://www.youtube.com/shorts/jNQXAC9IVRw", "https://www.youtube.com/embed/jNQXAC9IVRw?rel=0",
        "https://www.youtube.com/live/jNQXAC9IVRw", "https://music.youtube.com/watch?v=jNQXAC9IVRw&list=RD" };
    for (const char* text : good) {
        Check(VideoPlayer::FindId(text) == "jNQXAC9IVRw", text);
    }
    const char* bad[] = { "", "hello", "jNQXAC9IVR", "jNQXAC9IVRwX", "jNQXAC9IV|w", "https://evil.com/watch?v=jNQXAC9IVRw", "https://evil.com/youtube.com/watch?v=jNQXAC9IVRw",
        "https://notyoutube.com/watch?v=jNQXAC9IVRw", "https://www.youtube.com/watch?list=PL123", "https://www.youtube.com/watch?v=jNQXAC9IVRwXX", "https://www.youtube.com/" };
    for (const char* text : bad) {
        Check(VideoPlayer::FindId(text).empty(), *text ? text : "(empty)");
    }
}

template <class F>
static bool Wait(double seconds, F done) {
    for (const ULONGLONG end = GetTickCount64() + ULONGLONG(seconds * 1000); GetTickCount64() < end; Sleep(20)) {
        if (done()) {
            return true;
        }
    }
    return false;
}

int main(int argc, char** argv) {
    Ids();
    if (argc < 2) {
        return s_failed;
    }
    const std::string video = argv[1];
    VideoPlayer::SetVolume(1);

    VideoPlayer::Answer answer;
    ULONGLONG from = GetTickCount64();
    VideoPlayer::Ask(video);
    const bool answered = Wait(20, [&] { return VideoPlayer::TakeAnswer(answer); });
    printf("asked: %d good %d error %d live %d length %.2f title '%s' after %llu ms\n", answered, answer.good, answer.error, answer.live, answer.length, answer.title.c_str(), GetTickCount64() - from);
    Check(answered && answer.good && answer.length > 0 && !answer.title.empty(), "length and title of a video");

    from = GetTickCount64();
    VideoPlayer::Play(video, 5.0);
    std::vector<uint32_t> pixels;
    const bool playing = Wait(20, [&] { return VideoPlayer::GetStatus().state == VideoPlayer::State::Playing; });
    printf("playing: %d after %llu ms, error %d\n", playing, GetTickCount64() - from, VideoPlayer::GetStatus().error);
    Check(playing, "the video plays");
    int pictures = 0;
    double took = 0;
    const ULONGLONG count = GetTickCount64();
    Wait(8, [&] {
        LARGE_INTEGER a, b, f;
        QueryPerformanceCounter(&a);
        if (VideoPlayer::TakePicture(pixels)) {
            pictures++;
            QueryPerformanceCounter(&b);
            QueryPerformanceFrequency(&f);
            took = (std::max)(took, double(b.QuadPart - a.QuadPart) / f.QuadPart * 1000);
        }
        return false;
    });
    printf("%.1f pictures a second, the longest hand-over %.2f ms\n", pictures * 1000.0 / (GetTickCount64() - count), took);
    size_t lit = 0;
    for (uint32_t p : pixels.empty() ? pixels : std::vector<uint32_t>(pixels.begin(), pixels.begin() + VideoPlayer::WIDTH * VideoPlayer::HEIGHT)) {
        lit += (p & 0xFF) + (p >> 8 & 0xFF) + (p >> 16 & 0xFF) > 60;
    }
    Check(pictures > 20 && lit > VideoPlayer::WIDTH * VideoPlayer::HEIGHT / 10, "it gives a moving picture that is not black");
    if (!pixels.empty()) {
        Save("picture.bmp", pixels);
        uint32_t w, h, at = VideoPlayer::Level(3, w, h);
        double big = 0, small = 0;
        for (uint32_t i = 0; i < VideoPlayer::WIDTH * VideoPlayer::HEIGHT; i++) big += pixels[i] >> 8 & 0xFF;
        for (uint32_t i = 0; i < w * h; i++) small += pixels[at + i] >> 8 & 0xFF;
        big /= VideoPlayer::WIDTH * VideoPlayer::HEIGHT;
        small /= w * h;
        printf("green on average %.1f, at an eighth (%u x %u) %.1f, %zu pixels in all\n", big, w, h, small, pixels.size());
        Check(w == VideoPlayer::WIDTH / 8 && h == VideoPlayer::HEIGHT / 8 && fabs(big - small) < 2, "the smaller sizes show the same");
        Check(VideoPlayer::Level(~0u, w, h) == pixels.size() && w == 1 && h == 1, "down to one pixel");
    }
    const VideoPlayer::Status status = VideoPlayer::GetStatus();
    const double should = 5.0 + (GetTickCount64() - from) / 1000.0;
    printf("at %.2f, should be %.2f of %.2f\n", status.at, should, status.length);
    Check(fabs(status.at - should) < 2.0, "it is where everybody else is");

    // The same video twice in a row starts over.
    VideoPlayer::Play(video, 0.0);
    Check(Wait(10, [&] { const auto now = VideoPlayer::GetStatus(); return now.state == VideoPlayer::State::Playing && now.at > 0.1 && now.at < 6; }), "the same video again starts over");

    VideoPlayer::Stop();
    Sleep(300);
    Check(VideoPlayer::GetStatus().state == VideoPlayer::State::Idle && !VideoPlayer::TakePicture(pixels), "stopped");
    VideoPlayer::Ask("AAAAAAAAAAA");
    Wait(20, [&] { return VideoPlayer::TakeAnswer(answer); });
    printf("a video that is not there: error %d\n", answer.error);
    Check(!answer.good && answer.error != -1, "a video that is not there is refused");
    from = GetTickCount64();
    VideoPlayer::Close();
    printf("closed in %llu ms\n", GetTickCount64() - from);
    Check(VideoPlayer::GetStatus().state == VideoPlayer::State::Off, "closed");
    printf("%d failed\n", s_failed);
    return s_failed;
}
