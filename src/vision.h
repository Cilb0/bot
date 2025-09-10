#pragma once
#include <string>
#include <optional>
#include <opencv2/opencv.hpp>

struct MatchResult {
    int x, y;
    double confidence;
};

bool loadMobTemplate(const std::string& filename);
std::optional<MatchResult> findMobOnScreen();
void showTemplatePreview();
