#pragma once

#include "hm/dependecy.hpp"
#include "hm/parser/var.hpp"
#include "hp/colors/color.hpp"
#include <string>
#include <vector>

struct PackageConfig {
    std::string output;
    std::vector<std::string> files;
};

struct TaskConfig {
    std::string name;
    std::string output;
    std::vector<std::string> checks;
    std::vector<std::string> commands;
};

struct SubsetEntry {
    std::string path;
    std::string target;
};

struct Config {
    double parseTime = 0.0;
    double fetchTime = 0.0;
    double dependencyTime = 0.0;
    double executeTime = 0.0;

    hm::Var var;

    std::string name;
    std::string compiler;
    std::string version;
    std::string output;
    std::string flags;
    std::string inputFile;
    std::string includes;
    std::string modules;
    std::string Precmd;
    std::string Postcmd;
    std::string kind;
    std::string pch;
    std::string sanitize;
    std::string linker;
    std::string target;
    std::string run_afterCmd;
    std::string run_beforeCmd;

    std::vector<std::string> preBuild;
    std::vector<std::string> postBuild;

    std::vector<std::string> includeFiles;
    std::vector<std::string> v_inputFiles;
    std::vector<std::string> v_Flags;
    std::vector<std::string> v_Modules;
    std::vector<std::string> v_Github;
    std::vector<std::string> v_Postcmd;
    std::vector<std::string> v_Precmd;
    std::vector<std::string> v_Errors;
    std::vector<std::string> v_Copy;
    std::vector<std::string> v_Depends;
    std::vector<std::string> v_Gens;
    std::vector<std::string> v_Sanitize;
    std::vector<std::string> v_PkgConfig;
    std::vector<PackageConfig> v_Packages;
    std::vector<TaskConfig> v_Tasks;

    std::map<std::string, hm::Dependency> dep;
    std::map<std::string, hp::Color> v_Info;
    std::map<std::string, std::string> v_Vars;
    std::vector<SubsetEntry> v_Subsets;
    std::map<std::string, double> v_Times;

    bool verbose = false;
    bool debug = false;
    bool dryRun = false;
    bool run = false;
    bool n_file = false;
    bool buildSere = false;
    bool create = false;
    bool allCfgs = false;
    bool json = false;
    bool seperate = true;
    bool rebuild = false;
    bool quiet = false;
    bool notify = false;
    bool time = false;
    bool check = false;
    bool watch = false;
    bool test = false;
    bool frozen = false;
    bool updateLock = false;
    bool strip = false;
    bool ccache = false;
    bool forceAuto = false;
    bool isDefault = false;
    bool autoDetect = true;
    bool msConformance = true;

    int jobs = 0;
};