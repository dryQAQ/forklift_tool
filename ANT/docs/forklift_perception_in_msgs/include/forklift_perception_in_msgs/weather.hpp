#pragma once
#include <forklift_perception_in_msgs/WeatherPipelineConfig.h>
#include <cmath>

namespace forklift_perception_in_msgs {
inline uint8_t weatherMode(const WeatherPipelineConfig& pipeline, uint8_t weather) {
  return weather & ((pipeline.rain.enabled ? WeatherPipelineConfig::RAIN : 0) |
                    (pipeline.snow.enabled ? WeatherPipelineConfig::SNOW : 0));
}

inline bool validPipeline(const WeatherPipelineConfig& pipeline) {
  const auto& rain = pipeline.rain;
  const auto& snow = pipeline.snow;
  return weatherMode(pipeline, pipeline.mode) == pipeline.mode &&
      std::isfinite(rain.weak_intensity_threshold) && rain.weak_intensity_threshold >= 0 &&
      rain.min_filter_range_m >= 0 && rain.min_filter_range_m < rain.max_filter_range_m &&
      std::isfinite(rain.max_filter_range_m) && rain.min_spatial_neighbors > 0 &&
      rain.max_input_points > 0 && rain.max_removed_ratio >= 0 && rain.max_removed_ratio <= 1 &&
      std::isfinite(rain.neighbor_radius_m) && rain.neighbor_radius_m > 0 &&
      std::isfinite(rain.temporal_tolerance_m) && rain.temporal_tolerance_m > 0 &&
      std::isfinite(snow.neighbor_radius_m) && snow.neighbor_radius_m > 0;
}
}
