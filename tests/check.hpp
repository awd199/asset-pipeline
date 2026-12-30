#pragma once

#include "asset.hpp"
#include <iostream>
#include <stdexcept>

#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error( \
    std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #__VA_ARGS__); } while (false)

template<class F>
void rejects(F action, std::string_view message) {
    try {
        action();
    } catch (const std::exception& e) {
        if (std::string_view(e.what()).find(message) != std::string_view::npos) return;
        throw std::runtime_error("Expected '" + std::string(message) + "' in: " + e.what());
    }
    throw std::runtime_error("Expected error: " + std::string(message));
}
