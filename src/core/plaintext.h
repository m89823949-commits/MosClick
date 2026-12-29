#pragma once

#include <string>
#include <vector>

#include "blocks.h"

std::wstring runsText(const std::vector<Run>& runs);
std::wstring renderPlain(const std::vector<Block>& blocks);
