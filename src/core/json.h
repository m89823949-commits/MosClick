#pragma once

#include <string>
#include <utility>
#include <vector>

struct JVal {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false;
    double num = 0;
    long long inum = 0;
    bool hasInt = false;
    std::string str;
    std::vector<JVal> arr;
    std::vector<std::pair<std::string, JVal>> obj;

    const JVal* get(const std::string& key) const;
    std::string asStr() const { return type == Str ? str : std::string(); }
    bool asInt(long long& out) const;
    bool asDouble(double& out) const;
};

bool jsonParse(const std::string& text, JVal& out);
