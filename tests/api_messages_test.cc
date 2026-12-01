#include "api_messages.h"

#include <chrono>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace unlimited_svg {
namespace {

nlohmann::json ParseLine(const std::string& line) {
  EXPECT_FALSE(line.empty());
  EXPECT_EQ(line.back(), '\n');
  return nlohmann::json::parse(line);
}

TEST(ApiMessagesTest, StatusLine) {
  EXPECT_EQ(ParseLine(StatusLine(false))["status"], "running");
  EXPECT_EQ(ParseLine(StatusLine(true))["status"], "queued");
}

TEST(ApiMessagesTest, TextLineEscapesAndKeepsUtf8) {
  const auto json = ParseLine(TextLine("<svg a=\"1\">\n\xC3\xA4"));
  EXPECT_EQ(json["t"], "<svg a=\"1\">\n\xC3\xA4");
}

TEST(ApiMessagesTest, TextLineReplacesInvalidUtf8) {
  const std::string line = TextLine("ok\xFF");
  EXPECT_NO_THROW(ParseLine(line));
}

TEST(ApiMessagesTest, SummaryLine) {
  ConversionSummary summary;
  summary.outcome = ConversionOutcome::kTokenLimit;
  summary.prompt_tokens = 1061;
  summary.generated_tokens = 500;
  summary.prompt_time = std::chrono::milliseconds(500);
  summary.generation_time = std::chrono::seconds(2);
  const auto json = ParseLine(SummaryLine(summary));
  EXPECT_EQ(json["done"], true);
  EXPECT_EQ(json["complete"], false);
  EXPECT_EQ(json["aborted"], false);
  EXPECT_EQ(json["prompt_tokens"], 1061);
  EXPECT_EQ(json["tokens"], 500);
  EXPECT_DOUBLE_EQ(json["tokens_per_second"].get<double>(), 250.0);
}

TEST(ApiMessagesTest, ErrorLine) {
  const auto json =
      ParseLine(ErrorLine(Error(ErrorCode::kInvalidArgument, "bad image")));
  EXPECT_EQ(json["error"], "bad image");
}

TEST(ApiMessagesTest, ServerStatusShowsOnlyTheModelFileName) {
  const auto json = nlohmann::json::parse(
      ServerStatusJson("/secret/dir/model.gguf", true, 30000));
  EXPECT_EQ(json["model"], "model.gguf");
  EXPECT_EQ(json["busy"], true);
  EXPECT_EQ(json["max_tokens"], 30000);
}

TEST(ParseTemperatureParameterTest, MissingMeansGreedy) {
  const auto temperature = ParseTemperatureParameter(std::nullopt);
  ASSERT_TRUE(temperature.ok());
  EXPECT_TRUE(temperature.value().is_greedy());
}

TEST(ParseTemperatureParameterTest, AcceptsValidValues) {
  const auto temperature = ParseTemperatureParameter("0.35");
  ASSERT_TRUE(temperature.ok());
  EXPECT_FLOAT_EQ(temperature.value().value(), 0.35F);
  EXPECT_TRUE(ParseTemperatureParameter("0").ok());
  EXPECT_TRUE(ParseTemperatureParameter("2").ok());
}

TEST(ParseTemperatureParameterTest, RejectsInvalidValues) {
  EXPECT_FALSE(ParseTemperatureParameter("").ok());
  EXPECT_FALSE(ParseTemperatureParameter("abc").ok());
  EXPECT_FALSE(ParseTemperatureParameter("0.5x").ok());
  EXPECT_FALSE(ParseTemperatureParameter("-0.1").ok());
  const auto too_high = ParseTemperatureParameter("2.5");
  ASSERT_FALSE(too_high.ok());
  EXPECT_EQ(too_high.error().message(), "temperature must be between 0 and 2");
  EXPECT_FALSE(ParseTemperatureParameter("nan").ok());
  EXPECT_FALSE(ParseTemperatureParameter("inf").ok());
}

}  // namespace
}  // namespace unlimited_svg
