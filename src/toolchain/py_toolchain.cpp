#include "hm/process/process.hpp"
#include "hm/toolchain/compiler.hpp"

namespace hm {

    class PyCompiler : public Compiler {
      public:
        std::string name() const override {
            return "python";
        }
        std::string binary() const override {
            if (!hm::Process::exists("python"))
                return "python3";
            return "python";
        }
        std::string archiveBinary() const override {
            return "";
        }
        std::string objectExt() const override {
            return ".pyc";
        }
        std::string pchExtension() const override {
            return "";
        }

        std::string includeFlag(const std::string &) const override {
            return "";
        }

        std::vector<std::string> pchCreateArgs(const std::string &, const std::string &) const override {
            return {};
        }
        std::vector<std::string> pchUseArgs(const std::string &, const std::string &) const override {
            return {};
        }

        std::vector<std::string> compileArgs(const std::string &src) const override {
            return {"-m", "py_compile", src};
        }

        std::vector<std::string> objectOutputArgs(const std::string &) const override {
            return {};
        }

        std::vector<std::string> executableOutputArgs(const std::string &) const override {
            return {};
        }

        std::vector<std::string> depArgs() const override {
            return {};
        }

        bool writesDepFile() const override {
            return false;
        }

        bool supportsSeparate() const override {
            return false;
        }

        bool isPy() const override {
            return true;
        }

        std::vector<std::string> directBuildArgs(const std::vector<std::string> &inputs, const std::string &) const override {
            std::vector<std::string> args = {"-m", "py_compile"};
            args.insert(args.end(), inputs.begin(), inputs.end());
            return args;
        }
    };

    std::unique_ptr<Compiler> makePyCompiler() {
        return std::make_unique<PyCompiler>();
    }

} // namespace hm