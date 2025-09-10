#define NOMINMAX
#include "vision.h"
#include <windows.h>
#include <opencv2/imgproc.hpp>
#include <opencv2/highgui.hpp>
#include <limits>

// Global MOB template
cv::Mat mobTemplate;

// --- Sanal ekran (tüm monitörler) görüntüsü: BGRA -> BGR ---
static cv::Mat captureVirtualScreenBGR(RECT& vrect) {
    vrect.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    vrect.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    vrect.right = vrect.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    vrect.bottom = vrect.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);

    const int width = vrect.right - vrect.left;
    const int height = vrect.bottom - vrect.top;

    HDC hdcScreen = GetDC(NULL);                   // tüm ekran
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hbmp = CreateCompatibleBitmap(hdcScreen, width, height);
    HGDIOBJ old = SelectObject(hdcMem, hbmp);

    BitBlt(hdcMem, 0, 0, width, height, hdcScreen, vrect.left, vrect.top, SRCCOPY);

    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(BITMAPINFOHEADER);
    bi.biWidth = width;
    bi.biHeight = -height;        // top-left origin
    bi.biPlanes = 1;
    bi.biBitCount = 32;             // BGRA
    bi.biCompression = BI_RGB;

    cv::Mat bgra(height, width, CV_8UC4);
    GetDIBits(hdcMem, hbmp, 0, height, bgra.data, (BITMAPINFO*)&bi, DIB_RGB_COLORS);

    // Temizlik
    SelectObject(hdcMem, old);
    DeleteObject(hbmp);
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);

    cv::Mat bgr;
    if (!bgra.empty())
        cv::cvtColor(bgra, bgr, cv::COLOR_BGRA2BGR);
    return bgr;
}

// --- MOB PNG yükle ---
bool loadMobTemplate(const std::string& filename) {
    mobTemplate = cv::imread(filename, cv::IMREAD_COLOR);
    return !mobTemplate.empty();
}

// --- MOB bul: threshold üstündekiler arasýnda EKRAN ORTASINA EN YAKIN olaný seç
// Döndürdüðü x,y: MUTLAK ekran koordinatý (týklanacak MERKEZ)
std::optional<MatchResult> findMobOnScreen(double threshold) {
    if (mobTemplate.empty()) return std::nullopt;

    RECT vrect{};
    cv::Mat screenshot = captureVirtualScreenBGR(vrect);
    if (screenshot.empty()) return std::nullopt;

    cv::Mat result;
    try {
        cv::matchTemplate(screenshot, mobTemplate, result, cv::TM_CCOEFF_NORMED);
    }
    catch (...) {
        return std::nullopt;
    }

    // Ekran (sanal) merkezi
    const int screenW = screenshot.cols;
    const int screenH = screenshot.rows;
    const cv::Point screenCenter(screenW / 2, screenH / 2);

    // Tüm adaylar
    std::vector<cv::Point> locs;
    std::vector<double> confs;
    for (int y = 0; y < result.rows; ++y) {
        const float* row = result.ptr<float>(y);
        for (int x = 0; x < result.cols; ++x) {
            if (row[x] >= threshold) {
                locs.emplace_back(x, y);  // ÞABLONUN SOL-ÜSTÜ (screenshot koordinatý)
                confs.emplace_back(row[x]);
            }
        }
    }

    if (locs.empty()) {
        // Debug: en yüksek eþleþmeyi iþaretleyip kaydedelim
        double minVal = 0, maxVal = 0; cv::Point minLoc, maxLoc;
        cv::minMaxLoc(result, &minVal, &maxVal, &minLoc, &maxLoc);
        try {
            cv::rectangle(screenshot,
                cv::Rect(maxLoc.x, maxLoc.y, mobTemplate.cols, mobTemplate.rows),
                cv::Scalar(0, 0, 255), 2);
            cv::imwrite("last_match.png", screenshot);
        }
        catch (...) {}
        return std::nullopt;
    }

    // Ekran merkezine en yakýn adayý seç
    int bestIdx = 0;
    double bestDist = std::numeric_limits<double>::max();
    for (int i = 0; i < (int)locs.size(); ++i) {
        const int mobCx = locs[i].x + mobTemplate.cols / 2;
        const int mobCy = locs[i].y + mobTemplate.rows / 2;
        const double d = cv::norm(screenCenter - cv::Point(mobCx, mobCy));
        if (d < bestDist) {
            bestDist = d;
            bestIdx = i;
        }
    }

    const cv::Point bestTopLeft = locs[bestIdx];
    const double bestConf = confs[bestIdx];

    // MUTLAK ekran merkez koordinatý = sanal ofset + (þablon merkezi)
    const int absX = vrect.left + bestTopLeft.x + mobTemplate.cols / 2;
    const int absY = vrect.top + bestTopLeft.y + mobTemplate.rows / 2;

    // Debug: seçilen adayý çiz
    try {
        cv::rectangle(screenshot,
            cv::Rect(bestTopLeft.x, bestTopLeft.y, mobTemplate.cols, mobTemplate.rows),
            cv::Scalar(0, 255, 0), 2);
        cv::circle(screenshot, cv::Point(bestTopLeft.x + mobTemplate.cols / 2,
            bestTopLeft.y + mobTemplate.rows / 2),
            10, cv::Scalar(0, 0, 255), 2);
        cv::imwrite("last_match.png", screenshot);
    }
    catch (...) {}

    return MatchResult{ absX, absY, bestConf }; // MUTLAK MERKEZ
}

// --- Þablon önizleme ---
void showTemplatePreview() {
    if (!mobTemplate.empty()) {
        cv::imshow("MOB Template", mobTemplate);
        cv::waitKey(0);
        cv::destroyAllWindows();
    }
}
