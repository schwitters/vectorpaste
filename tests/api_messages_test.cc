#include "api_messages.h"

#include <chrono>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace vectorpaste {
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

TEST(ApiMessagesTest, SummaryLineReportsLoop) {
  ConversionSummary summary;
  summary.outcome = ConversionOutcome::kRepetitionLoop;
  summary.loop_period = 2;
  const auto json = ParseLine(SummaryLine(summary));
  EXPECT_EQ(json["loop"], true);
  EXPECT_EQ(json["complete"], false);
  EXPECT_EQ(json["loop_period"], 2);
  EXPECT_FALSE(ParseLine(SummaryLine(ConversionSummary{})).contains("loop_period"));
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

TEST(ApiMessagesTest, SummaryLineWithQuality) {
  ConversionSummary summary;
  SvgEvaluation evaluation;
  evaluation.metrics.f1 = 0.75;
  evaluation.worst_tile_in_input = TileFinding{PixelRect{1, 2, 3, 4}, 0.5};
  evaluation.svg.paths = 7;
  const auto json = ParseLine(SummaryLine(summary, evaluation));
  EXPECT_DOUBLE_EQ(json["quality"]["f1"].get<double>(), 0.75);
  EXPECT_EQ(json["quality"]["worst_tile"]["x"], 1);
  EXPECT_DOUBLE_EQ(json["quality"]["worst_tile"]["error"].get<double>(), 0.5);
  EXPECT_EQ(json["quality"]["svg_paths"], 7);
  EXPECT_FALSE(json.contains("quality_error"));
}

TEST(ApiMessagesTest, SummaryLineWithQualityError) {
  const std::optional<Result<SvgEvaluation>> failed =
      Result<SvgEvaluation>(Error(ErrorCode::kInvalidArgument, "no svg"));
  const auto json = ParseLine(SummaryLine(ConversionSummary{}, failed));
  EXPECT_EQ(json["quality_error"], "no svg");
  EXPECT_FALSE(json.contains("quality"));
}

TEST(ApiMessagesTest, SummaryLineWithoutEvaluationHasNoQuality) {
  const auto json = ParseLine(SummaryLine(ConversionSummary{}));
  EXPECT_FALSE(json.contains("quality"));
  EXPECT_FALSE(json.contains("quality_error"));
}

TEST(ApiMessagesTest, EvaluationJsonWithoutTile) {
  const auto json = nlohmann::json::parse(EvaluationJson(SvgEvaluation{}));
  EXPECT_TRUE(json["worst_tile"].is_null());
  EXPECT_DOUBLE_EQ(json["ssim"].get<double>(), 1.0);
  EXPECT_EQ(json["verdict"], "match");
  EXPECT_EQ(json["tolerance_px"], kDefaultMatchRadius);
}

TEST(ApiMessagesTest, EvaluationJsonReportsVerdictAndTolerance) {
  SvgEvaluation evaluation;
  evaluation.metrics.f1 = 0.9;
  evaluation.metrics.match_radius = 4;
  const auto json = nlohmann::json::parse(EvaluationJson(evaluation));
  EXPECT_EQ(json["verdict"], "visible");
  EXPECT_EQ(json["tolerance_px"], 4);
}

TEST(ParseToleranceParameterTest, MissingMeansDefault) {
  const auto options = ParseToleranceParameter(std::nullopt);
  ASSERT_TRUE(options.ok());
  EXPECT_EQ(options.value().match_radius, kDefaultMatchRadius);
}

TEST(ParseToleranceParameterTest, AcceptsWholeNumbersInRange) {
  EXPECT_EQ(ParseToleranceParameter("0").value().match_radius, 0U);
  EXPECT_EQ(ParseToleranceParameter("4").value().match_radius, 4U);
  EXPECT_EQ(ParseToleranceParameter("8").value().match_radius, 8U);
}

TEST(ParseToleranceParameterTest, RejectsInvalidValues) {
  EXPECT_FALSE(ParseToleranceParameter("").ok());
  EXPECT_FALSE(ParseToleranceParameter("-1").ok());
  EXPECT_FALSE(ParseToleranceParameter("1.5").ok());
  EXPECT_FALSE(ParseToleranceParameter("abc").ok());
  const auto too_high = ParseToleranceParameter("9");
  ASSERT_FALSE(too_high.ok());
  EXPECT_EQ(too_high.error().message(),
            "tolerance '9' must be a whole number from 0 to 8");
}

TEST(ParseFlagParameterTest, Values) {
  EXPECT_FALSE(ParseFlagParameter("evaluate", std::nullopt).value());
  EXPECT_TRUE(ParseFlagParameter("evaluate", "").value());
  EXPECT_TRUE(ParseFlagParameter("evaluate", "true").value());
  EXPECT_TRUE(ParseFlagParameter("evaluate", "1").value());
  EXPECT_FALSE(ParseFlagParameter("evaluate", "False").value());
  EXPECT_FALSE(ParseFlagParameter("evaluate", "maybe").ok());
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
}  // namespace vectorpaste
