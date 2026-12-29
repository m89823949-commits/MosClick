#pragma once

#include <string>
#include <utility>
#include <vector>

struct Run {
    std::wstring text;
    bool bold = false;
    bool italic = false;
    bool code = false;
    bool strike = false;
    std::wstring link;
};

struct Block {
    enum Kind { Paragraph, Heading, List, Code, Table, Quote };
    Kind kind = Paragraph;
    std::vector<Run> runs;
    int level = 0;
    bool ordered = false;
    std::vector<std::pair<int, std::vector<Run>>> items;
    std::vector<int> numbers;  // explicit numbers for ordered lists, when known
    std::wstring lang;
    std::wstring code;
    std::vector<std::vector<Run>> header;
    std::vector<std::vector<std::vector<Run>>> rows;
};
