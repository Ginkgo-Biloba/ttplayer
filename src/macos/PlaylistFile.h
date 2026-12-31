#pragma once
#import <Foundation/Foundation.h>
#include "Playlist.hpp"
#include <optional>

namespace playlist {
std::optional<std::vector<Track>> readM3U(NSURL *file, bool ignoreMissing);
bool writeM3U8(NSURL *file, const List &list);
}
