#include "config.h"

#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace unlimited_svg {
namespace {

// Test doubles for the environment and the file system.
class ConfigTest : public ::testing::Test {
 protected:
  Result<LoadedConfig> Load(const std::vector<std::string>& arguments) {
    return LoadConfig(
        arguments,
        [this](std::string_view name) -> std::optional<std::string> {
          const auto it = environment_.find(std::string(name));
          if (it == environment_.end()) return std::nullopt;
          return it->second;
        },
        [this](const std::filesystem::path& path) -> Result<std::string> {
          const auto it = files_.find(path.generic_string());
          if (it == files_.end()) {
            return Error(ErrorCode::kNotFound, "cannot open " + path.string());
          }
          return it->second;
        });
  }

  std::map<std::string, std::string> environment_;
  std::map<std::string, std::string> files_;
};

const std::vector<std::string> kRequired = {"-m", "model.gguf", "--mmproj",
                                            "mmproj.gguf"};

std::vector<std::string> WithRequired(std::vector<std::string> extra) {
  std::vector<std::string> arguments = kRequired;
  arguments.insert(arguments.end(), extra.begin(), extra.end());
  return arguments;
}

TEST_F(ConfigTest, Defaults) {
  const auto loaded = Load(kRequired);
  ASSERT_TRUE(loaded.ok()) << loaded.error().message();
  const ServerConfig& config = loaded.value().config;
  EXPECT_EQ(loaded.value().action, StartupAction::kRunServer);
  EXPECT_EQ(config.model_path, "model.gguf");
  EXPECT_EQ(config.mmproj_path, "mmproj.gguf");
  EXPECT_EQ(config.host, "127.0.0.1");
  EXPECT_EQ(config.port, 8765);
  EXPECT_EQ(config.gpu_layers, 99U);
  EXPECT_EQ(config.context_size, 32768U);
  EXPECT_EQ(config.max_tokens, 30000U);
  EXPECT_EQ(config.threads, 0U);
  EXPECT_EQ(config.loop_min_bytes, 512U);
  EXPECT_FALSE(config.verbose);
}

TEST_F(ConfigTest, LoopDetectionOption) {
  EXPECT_EQ(Load(WithRequired({"--loop-min-bytes", "0"})).value().config
                .loop_min_bytes,
            0U);
  environment_ = {{"UNLIMITED_SVG_LOOP_MIN_BYTES", "2048"}};
  EXPECT_EQ(Load(kRequired).value().config.loop_min_bytes, 2048U);
  EXPECT_FALSE(Load(WithRequired({"--loop-min-bytes", "100000"})).ok());
}

TEST_F(ConfigTest, LongAndShortOptions) {
  const auto loaded = Load(
      {"--model", "a.gguf", "--mmproj", "b.gguf", "--host", "0.0.0.0", "--port",
       "9000", "-ngl", "0", "-c", "4096", "-n", "100", "-t", "8", "-v"});
  ASSERT_TRUE(loaded.ok()) << loaded.error().message();
  const ServerConfig& config = loaded.value().config;
  EXPECT_EQ(config.host, "0.0.0.0");
  EXPECT_EQ(config.port, 9000);
  EXPECT_EQ(config.gpu_layers, 0U);
  EXPECT_EQ(config.context_size, 4096U);
  EXPECT_EQ(config.max_tokens, 100U);
  EXPECT_EQ(config.threads, 8U);
  EXPECT_TRUE(config.verbose);
}

TEST_F(ConfigTest, HelpWinsOverEverythingElse) {
  const auto loaded = Load({"--port", "nonsense", "--help"});
  ASSERT_TRUE(loaded.ok());
  EXPECT_EQ(loaded.value().action, StartupAction::kShowHelp);
  EXPECT_EQ(Load({"-h"}).value().action, StartupAction::kShowHelp);
}

TEST_F(ConfigTest, EnvironmentVariables) {
  environment_ = {{"UNLIMITED_SVG_MODEL", "env-model.gguf"},
                  {"UNLIMITED_SVG_MMPROJ", "env-mmproj.gguf"},
                  {"UNLIMITED_SVG_PORT", "1234"},
                  {"UNLIMITED_SVG_GPU_LAYERS", "12"},
                  {"UNLIMITED_SVG_VERBOSE", "yes"}};
  const auto loaded = Load({});
  ASSERT_TRUE(loaded.ok()) << loaded.error().message();
  EXPECT_EQ(loaded.value().config.model_path, "env-model.gguf");
  EXPECT_EQ(loaded.value().config.port, 1234);
  EXPECT_EQ(loaded.value().config.gpu_layers, 12U);
  EXPECT_TRUE(loaded.value().config.verbose);
}

TEST_F(ConfigTest, PrecedenceFileThenEnvironmentThenCommandLine) {
  files_["conf/server.json"] =
      R"({"model": "file-model.gguf", "mmproj": "/abs/mmproj.gguf",
          "port": 1111, "host": "10.0.0.1", "threads": 3, "verbose": true})";
  environment_ = {{"UNLIMITED_SVG_CONFIG", "conf/server.json"},
                  {"UNLIMITED_SVG_PORT", "2222"},
                  {"UNLIMITED_SVG_HOST", "10.0.0.2"}};
  const auto loaded = Load({"--port", "3333"});
  ASSERT_TRUE(loaded.ok()) << loaded.error().message();
  const ServerConfig& config = loaded.value().config;
  EXPECT_EQ(config.port, 3333);            // command line beats environment
  EXPECT_EQ(config.host, "10.0.0.2");      // environment beats file
  EXPECT_EQ(config.threads, 3U);           // file beats default
  EXPECT_TRUE(config.verbose);
  // relative paths in the file are resolved against its directory
  EXPECT_EQ(config.model_path.generic_string(), "conf/file-model.gguf");
  EXPECT_EQ(config.mmproj_path.generic_string(), "/abs/mmproj.gguf");
}

TEST_F(ConfigTest, ConfigOptionBeatsConfigEnvironment) {
  files_["a.json"] = R"({"port": 1111})";
  files_["b.json"] = R"({"port": 2222})";
  environment_ = {{"UNLIMITED_SVG_CONFIG", "a.json"}};
  const auto loaded = Load(WithRequired({"--config", "b.json"}));
  ASSERT_TRUE(loaded.ok()) << loaded.error().message();
  EXPECT_EQ(loaded.value().config.port, 2222);
}

TEST_F(ConfigTest, MissingRequiredFiles) {
  const auto no_model = Load({"--mmproj", "b.gguf"});
  ASSERT_FALSE(no_model.ok());
  EXPECT_NE(no_model.error().message().find("no language model"),
            std::string::npos);
  const auto no_mmproj = Load({"--model", "a.gguf"});
  ASSERT_FALSE(no_mmproj.ok());
  EXPECT_NE(no_mmproj.error().message().find("no vision projector"),
            std::string::npos);
}

TEST_F(ConfigTest, RejectsUnknownAndIncompleteArguments) {
  EXPECT_FALSE(Load(WithRequired({"--bogus"})).ok());
  EXPECT_FALSE(Load(WithRequired({"positional"})).ok());
  EXPECT_FALSE(Load(WithRequired({"--port"})).ok());
  EXPECT_FALSE(Load(WithRequired({"--config"})).ok());
}

TEST_F(ConfigTest, RejectsOutOfRangeNumbers) {
  EXPECT_FALSE(Load(WithRequired({"--port", "0"})).ok());
  EXPECT_FALSE(Load(WithRequired({"--port", "65536"})).ok());
  EXPECT_FALSE(Load(WithRequired({"--port", "80x"})).ok());
  EXPECT_FALSE(Load(WithRequired({"--port", "-1"})).ok());
  EXPECT_FALSE(Load(WithRequired({"-c", "1024"})).ok());
  EXPECT_FALSE(Load(WithRequired({"-n", "0"})).ok());
  EXPECT_FALSE(Load(WithRequired({"-t", "100000"})).ok());
  EXPECT_TRUE(Load(WithRequired({"--port", "65535"})).ok());
}

TEST_F(ConfigTest, RejectsInvalidHost) {
  EXPECT_FALSE(Load(WithRequired({"--host", ""})).ok());
  EXPECT_FALSE(Load(WithRequired({"--host", "a b"})).ok());
}

TEST_F(ConfigTest, InvalidEnvironmentValueNamesTheVariable) {
  environment_ = {{"UNLIMITED_SVG_VERBOSE", "maybe"}};
  const auto loaded = Load(kRequired);
  ASSERT_FALSE(loaded.ok());
  EXPECT_NE(loaded.error().message().find("UNLIMITED_SVG_VERBOSE"),
            std::string::npos);
}

TEST_F(ConfigTest, ConfigFileErrors) {
  files_["broken.json"] = "{not json";
  files_["array.json"] = "[1, 2]";
  files_["unknown.json"] = R"({"prot": 1})";
  files_["float.json"] = R"({"port": 1.5})";
  EXPECT_FALSE(Load(WithRequired({"--config", "missing.json"})).ok());
  EXPECT_FALSE(Load(WithRequired({"--config", "broken.json"})).ok());
  EXPECT_FALSE(Load(WithRequired({"--config", "array.json"})).ok());
  const auto unknown = Load(WithRequired({"--config", "unknown.json"}));
  ASSERT_FALSE(unknown.ok());
  EXPECT_NE(unknown.error().message().find("unknown key 'prot'"),
            std::string::npos);
  EXPECT_FALSE(Load(WithRequired({"--config", "float.json"})).ok());
}

TEST(ValidateModelFilesTest, ReportsMissingFiles) {
  ServerConfig config;
  config.model_path = "definitely/missing/model.gguf";
  config.mmproj_path = "definitely/missing/mmproj.gguf";
  const Status status = ValidateModelFiles(config);
  ASSERT_FALSE(status.ok());
  EXPECT_EQ(status.error().code(), ErrorCode::kNotFound);
}

TEST(UsageTextTest, ListsEveryOptionWithItsEnvironmentVariable) {
  const std::string usage = UsageText("server");
  for (const char* expected :
       {"--config", "UNLIMITED_SVG_CONFIG", "--model", "UNLIMITED_SVG_MODEL",
        "--mmproj", "--host", "--port", "--gpu-layers",
        "UNLIMITED_SVG_GPU_LAYERS", "--context-size", "--max-tokens",
        "--threads", "--loop-min-bytes", "UNLIMITED_SVG_LOOP_MIN_BYTES",
        "--verbose", "--help"}) {
    EXPECT_NE(usage.find(expected), std::string::npos) << expected;
  }
}

}  // namespace
}  // namespace unlimited_svg
