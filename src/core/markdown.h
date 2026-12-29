#pragma once

#include <string>
#include <vector>

#include "blocks.h"

std::vector<Block> markdownToBlocks(const std::wstring& md);
