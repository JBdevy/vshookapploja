#pragma once

#include "hook_keys/TrackPlayer.hpp"
#include <memory>
#include <string>

std::unique_ptr<hook_keys::TrackDecoder> openAndroidTrack(const std::string& path, double renderRate);
