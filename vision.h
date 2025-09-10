#pragma once
#include <string>
#include <optional>
#include <opencv2/opencv.hpp>

struct MatchResult {
    // Artýk bu koordinatlar MUTLAK (ekran) koordinatlarýdýr: týklanacak merkez noktasý
    int x, y;
    double confidence;
};

// MOB þablon PNG yükle
bool loadMobTemplate(const std::string& filename);

// Eþikle (threshold) MOB bulup, ekran merkezine en yakýn olanýn MUTLAK merkez koordinatýný döndürür
std::optional<MatchResult> findMobOnScreen(double threshold);

// (isteðe baðlý) Þablonu önizleme
void showTemplatePreview();

// Global template
extern cv::Mat mobTemplate;
