// 命令列共用的小東西
#pragma once
#include <string>
#include <unordered_map>
#include <vector>

#include "../engine/core/json.h"

struct Args {
    std::vector<std::string> pos;
    std::unordered_map<std::string, std::string> opt;
    bool has(const char* k) const { return opt.count(k) > 0; }
    std::string get(const char* k, const std::string& d) const { auto it = opt.find(k); return it == opt.end() ? d : it->second; }
    int geti(const char* k, int d) const { auto it = opt.find(k); return it == opt.end() ? d : atoi(it->second.c_str()); }
    double getf(const char* k, double d) const { auto it = opt.find(k); return it == opt.end() ? d : atof(it->second.c_str()); }
};
Args parseArgs(int argc, char** argv, int from);
bool isDir(const std::string& p);
bool isFile(const std::string& p);
bool mkdirs(const std::string& p);
std::string engineHome();
bool loadPack(const std::string& path, mo::Json& pack, std::string* err);

int cmdForge(const Args& a);
int cmdShot(const Args& a);
int cmdCharacter(const Args& a);
int cmdProp(const Args& a);
int cmdMotion(const Args& a);
int cmdRun(const Args& a);
int cmdFly(const Args& a);
