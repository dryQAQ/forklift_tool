/**
 * @file point_cloud_to_image.cpp
 * @brief 点云转图片转换器实现
 */
#include "forklift_nav_deploy/point_cloud/point_cloud_to_image.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <ros/package.h>
#include <yaml-cpp/yaml.h>
#include <QFileInfo>
#include <QDir>
#include <limits>
#include <algorithm>
#include <map>
#include <numeric>
#include <fstream>

namespace forklift_nav {

QString PointCloudToImage::getDefaultConfigPath() {
    return QString::fromStdString(
        ros::package::getPath("forklift_nav_deploy") + "/config/pointcloud_to_image.yaml"
    );
}

bool PointCloudToImage::loadConfig(const QString& yamlPath, PointCloudToImageConfig& config) {
    try {
        YAML::Node yaml = YAML::LoadFile(yamlPath.toStdString());

        // 图片配置
        if (yaml["image"]) {
            YAML::Node img = yaml["image"];
            if (img["resolution"]) config.resolution = img["resolution"].as<double>();
            if (img["width"]) config.width = img["width"].as<int>();
            if (img["height"]) config.height = img["height"].as<int>();
            if (img["origin_x"]) config.origin_x = img["origin_x"].as<double>();
            if (img["origin_y"]) config.origin_y = img["origin_y"].as<double>();
        }

        // 高度映射
        if (yaml["height_mapping"]) {
            YAML::Node hm = yaml["height_mapping"];
            if (hm["min_z"]) config.min_z = hm["min_z"].as<double>();
            if (hm["max_z"]) config.max_z = hm["max_z"].as<double>();
        }

        // 密度映射
        if (yaml["density_mapping"]) {
            YAML::Node dm = yaml["density_mapping"];
            if (dm["min_brightness"]) config.min_brightness = dm["min_brightness"].as<int>();
            if (dm["max_brightness"]) config.max_brightness = dm["max_brightness"].as<int>();
        }

        // 背景配置
        if (yaml["background"] && yaml["background"]["color"]) {
            YAML::Node bg = yaml["background"]["color"];
            if (bg.size() >= 3) {
                config.bg_r = bg[0].as<int>();
                config.bg_g = bg[1].as<int>();
                config.bg_b = bg[2].as<int>();
            }
        }

        // 地面去除配置
        if (yaml["floor_removal"]) {
            YAML::Node fr = yaml["floor_removal"];
            if (fr["enabled"]) config.floor_removal_enabled = fr["enabled"].as<bool>();
            if (fr["grid_size"]) config.floor_grid_size = fr["grid_size"].as<double>();
            if (fr["height_threshold"]) config.floor_height_threshold = fr["height_threshold"].as<double>();
        }

        LOG_INFO("PointCloudToImage: Loaded config from %s (floor_removal: enabled=%d, grid=%.2f, threshold=%.3f)",
                 yamlPath.toStdString().c_str(), config.floor_removal_enabled,
                 config.floor_grid_size, config.floor_height_threshold);
        return true;
    } catch (const std::exception& e) {
        LOG_ERROR("PointCloudToImage: Failed to load config: %s", e.what());
        return false;
    }
}

cv::Mat PointCloudToImage::convert(const sensor_msgs::PointCloud2::ConstPtr& cloud,
                                   const PointCloudToImageConfig& config,
                                   PointCloudImageTransform& outTransform) {
    outTransform = PointCloudImageTransform();

    if (!cloud || cloud->width * cloud->height == 0) {
        LOG_WARN("PointCloudToImage: Empty point cloud");
        return cv::Mat();
    }

    // 查找 x, y, z 字段偏移
    int x_offset = -1, y_offset = -1, z_offset = -1;
    for (const auto& field : cloud->fields) {
        if (field.name == "x") x_offset = field.offset;
        else if (field.name == "y") y_offset = field.offset;
        else if (field.name == "z") z_offset = field.offset;
    }

    if (x_offset < 0 || y_offset < 0 || z_offset < 0) {
        LOG_ERROR("PointCloudToImage: Missing x/y/z fields in point cloud");
        return cv::Mat();
    }

    if (cloud->data.empty()) {
        LOG_WARN("PointCloudToImage: Point cloud data is empty");
        return cv::Mat();
    }

    const uint8_t* data = cloud->data.data();
    size_t point_step = cloud->point_step;
    size_t num_points = cloud->width * cloud->height;

    // 如果启用地面去除，先统计每个网格的最低高度
    std::map<std::pair<int, int>, double> gridMinZ;
    size_t grid_point_count = 0;
    if (config.floor_removal_enabled && config.floor_grid_size > 0) {
        for (size_t i = 0; i < num_points; ++i) {
            size_t base = i * point_step;
            if (base + sizeof(float) * 3 > cloud->data.size()) break;

            const float* point = reinterpret_cast<const float*>(&data[base]);
            float x = point[x_offset / sizeof(float)];
            float y = point[y_offset / sizeof(float)];
            float z = point[z_offset / sizeof(float)];

            if (std::isnan(x) || std::isnan(y) || std::isnan(z)) continue;

            grid_point_count++;
            int gridX = static_cast<int>(std::floor(x / config.floor_grid_size));
            int gridY = static_cast<int>(std::floor(y / config.floor_grid_size));
            std::pair<int, int> gridKey = std::make_pair(gridX, gridY);

            auto it = gridMinZ.find(gridKey);
            if (it == gridMinZ.end()) {
                gridMinZ[gridKey] = z;
            } else {
                it->second = std::min(it->second, static_cast<double>(z));
            }
        }
        LOG_INFO("PointCloudToImage: Floor removal stats - %zu valid points, %zu grids, threshold=%.3fm, grid_size=%.2fm",
                 grid_point_count, gridMinZ.size(), config.floor_height_threshold, config.floor_grid_size);

        // 打印几个网格的最低高度作为示例
        int printed = 0;
        for (const auto& pair : gridMinZ) {
            if (printed++ >= 5) break;
            LOG_INFO("  Grid [%d, %d] min_z = %.4f", pair.first.first, pair.first.second, pair.second);
        }
    }

    // 第一遍: 统计边界和高度范围（同时过滤地面点）
    double min_x = std::numeric_limits<double>::max();
    double max_x = std::numeric_limits<double>::lowest();
    double min_y = std::numeric_limits<double>::max();
    double max_y = std::numeric_limits<double>::lowest();
    double min_z = config.min_z;
    double max_z = config.max_z;
    size_t filtered_count = 0;

    for (size_t i = 0; i < num_points; ++i) {
        size_t base = i * point_step;
        if (base + sizeof(float) * 3 > cloud->data.size()) break;

        const float* point = reinterpret_cast<const float*>(&data[base]);

        float x = point[x_offset / sizeof(float)];
        float y = point[y_offset / sizeof(float)];
        float z = point[z_offset / sizeof(float)];

        if (std::isnan(x) || std::isnan(y) || std::isnan(z)) continue;

        // 地面去除检查
        if (config.floor_removal_enabled && config.floor_grid_size > 0) {
            int gridX = static_cast<int>(std::floor(x / config.floor_grid_size));
            int gridY = static_cast<int>(std::floor(y / config.floor_grid_size));
            std::pair<int, int> gridKey = std::make_pair(gridX, gridY);

            auto it = gridMinZ.find(gridKey);
            if (it != gridMinZ.end()) {
                double floorZ = it->second;
                if (z <= floorZ + config.floor_height_threshold) {
                    // 这是一个地面点，跳过
                    filtered_count++;
                    continue;
                }
            }
        }

        min_x = std::min(min_x, static_cast<double>(x));
        max_x = std::max(max_x, static_cast<double>(x));
        min_y = std::min(min_y, static_cast<double>(y));
        max_y = std::max(max_y, static_cast<double>(y));
        min_z = std::min(min_z, static_cast<double>(z));
        max_z = std::max(max_z, static_cast<double>(z));
    }

    if (config.floor_removal_enabled) {
        LOG_INFO("PointCloudToImage: Filtered %zu ground points out of %zu total (%.1f%%), remaining %zu points",
                 filtered_count, num_points, 100.0 * filtered_count / num_points, num_points - filtered_count);
    }

    // 计算覆盖全部点云所需的图片尺寸
    double range_x = max_x - min_x;
    double range_y = max_y - min_y;

    // 添加边距 (5%)
    double margin_x = range_x * 0.05;
    double margin_y = range_y * 0.05;

    // 使用配置中的分辨率计算所需像素
    int width_needed = static_cast<int>((range_x + 2 * margin_x) / config.resolution);
    int height_needed = static_cast<int>((range_y + 2 * margin_y) / config.resolution);

    // 使用配置中的尺寸或自动计算的尺寸（取较大值）
    int img_width = std::max(config.width, width_needed);
    int img_height = std::max(config.height, height_needed);

    // 原点设置为点云范围的左下角
    double origin_x = min_x - margin_x;
    double origin_y = min_y - margin_y;

    LOG_INFO("PointCloudToImage: Bounding box X[%.2f, %.2f] Y[%.2f, %.2f] Z[%.2f, %.2f]",
             min_x, max_x, min_y, max_y, min_z, max_z);
    LOG_INFO("PointCloudToImage: Image size %dx%d (needed %dx%d), origin (%.2f, %.2f)",
             img_width, img_height, width_needed, height_needed, origin_x, origin_y);

    outTransform.origin_x = origin_x;
    outTransform.origin_y = origin_y;
    outTransform.resolution = config.resolution;
    outTransform.width = img_width;
    outTransform.height = img_height;

    // 创建白色背景图片
    cv::Mat image(img_height, img_width, CV_8UC3,
                  cv::Scalar(config.bg_b, config.bg_g, config.bg_r));

    // 统计每个像素的密度和最大高度
    std::vector<int> density(img_width * img_height, 0);
    std::vector<double> max_z_arr(img_width * img_height, min_z);

    // 第二遍: 统计密度和高度（同时过滤地面点）
    for (size_t i = 0; i < num_points; ++i) {
        size_t base = i * point_step;
        if (base + sizeof(float) * 3 > cloud->data.size()) break;

        const float* point = reinterpret_cast<const float*>(&data[base]);

        float x = point[x_offset / sizeof(float)];
        float y = point[y_offset / sizeof(float)];
        float z = point[z_offset / sizeof(float)];

        if (std::isnan(x) || std::isnan(y) || std::isnan(z)) continue;

        // 地面去除检查
        if (config.floor_removal_enabled && config.floor_grid_size > 0) {
            int gridX = static_cast<int>(std::floor(x / config.floor_grid_size));
            int gridY = static_cast<int>(std::floor(y / config.floor_grid_size));
            std::pair<int, int> gridKey = std::make_pair(gridX, gridY);

            auto it = gridMinZ.find(gridKey);
            if (it != gridMinZ.end()) {
                double floorZ = it->second;
                if (z <= floorZ + config.floor_height_threshold) {
                    // 这是一个地面点，跳过
                    continue;
                }
            }
        }

        int px = static_cast<int>((x - origin_x) / config.resolution);
        int py = static_cast<int>((y - origin_y) / config.resolution);

        // 翻转Y轴：笛卡尔坐标系 y 向上，图像坐标系 y 向下
        py = img_height - 1 - py;

        if (px >= 0 && px < img_width && py >= 0 && py < img_height) {
            int idx = py * img_width + px;
            density[idx]++;
            max_z_arr[idx] = std::max(max_z_arr[idx], static_cast<double>(z));
        }
    }

    // 统计第二遍的有效点数
    size_t rendered_points = 0;
    for (int i = 0; i < img_width * img_height; ++i) {
        if (density[i] > 0) rendered_points++;
    }
    LOG_INFO("PointCloudToImage: Second pass - %zu pixels have points, total density sum = %d",
             rendered_points, std::accumulate(density.begin(), density.end(), 0));

    // 第三遍: 渲染颜色
    for (int py = 0; py < img_height; ++py) {
        for (int px = 0; px < img_width; ++px) {
            int idx = py * img_width + px;
            if (density[idx] > 0) {
                double hue = heightToHue(max_z_arr[idx], min_z, max_z);
                int brightness = densityToBrightness(density[idx],
                                                     config.min_brightness,
                                                     config.max_brightness);

                cv::Vec3b color = hsvToRgb(hue, 255, brightness);
                image.at<cv::Vec3b>(py, px) = color;
            }
        }
    }

    LOG_INFO("PointCloudToImage: Converted %zu points to %dx%d image",
             num_points, img_width, img_height);
    return image;
}

cv::Mat PointCloudToImage::convert(const sensor_msgs::PointCloud2::ConstPtr& cloud,
                                   const PointCloudToImageConfig& config) {
    PointCloudImageTransform dummyTransform;
    return convert(cloud, config, dummyTransform);
}

bool PointCloudToImage::saveTransform(const PointCloudImageTransform& transform,
                                      const QString& outputPath) {
    try {
        QFileInfo info(outputPath);
        QString baseName = info.baseName();
        QDir dir = info.dir();
        if (!dir.exists()) {
            dir.mkpath(".");
        }

        QString transformPath = dir.filePath(baseName + "_transform.yaml");

        YAML::Node yaml;
        yaml["transform"]["origin_x"] = transform.origin_x;
        yaml["transform"]["origin_y"] = transform.origin_y;
        yaml["transform"]["resolution"] = transform.resolution;
        yaml["transform"]["width"] = transform.width;
        yaml["transform"]["height"] = transform.height;

        std::ofstream fout(transformPath.toStdString());
        if (!fout.is_open()) {
            LOG_ERROR("PointCloudToImage: Failed to open transform file %s",
                      transformPath.toStdString().c_str());
            return false;
        }

        fout << yaml;
        fout.close();

        LOG_INFO("PointCloudToImage: Saved transform to %s",
                 transformPath.toStdString().c_str());
        return true;
    } catch (const std::exception& e) {
        LOG_ERROR("PointCloudToImage: Failed to save transform: %s", e.what());
        return false;
    }
}

bool PointCloudToImage::loadTransform(const QString& yamlPath,
                                      PointCloudImageTransform& transform) {
    try {
        YAML::Node yaml = YAML::LoadFile(yamlPath.toStdString());
        if (yaml["transform"]) {
            YAML::Node t = yaml["transform"];
            if (t["origin_x"]) transform.origin_x = t["origin_x"].as<double>();
            if (t["origin_y"]) transform.origin_y = t["origin_y"].as<double>();
            if (t["resolution"]) transform.resolution = t["resolution"].as<double>();
            if (t["width"]) transform.width = t["width"].as<int>();
            if (t["height"]) transform.height = t["height"].as<int>();
        }

        LOG_INFO("PointCloudToImage: Loaded transform from %s (origin=(%.3f, %.3f), resolution=%.3f, size=%dx%d)",
                 yamlPath.toStdString().c_str(),
                 transform.origin_x, transform.origin_y,
                 transform.resolution, transform.width, transform.height);
        return true;
    } catch (const std::exception& e) {
        LOG_ERROR("PointCloudToImage: Failed to load transform: %s", e.what());
        return false;
    }
}

cv::Mat PointCloudToImage::convert(const sensor_msgs::PointCloud2::ConstPtr& cloud) {
    PointCloudToImageConfig config;
    QString configPath = getDefaultConfigPath();

    if (!QFile::exists(configPath)) {
        LOG_WARN("PointCloudToImage: Config file not found, using defaults");
        return convert(cloud, config);
    }

    if (!loadConfig(configPath, config)) {
        LOG_WARN("PointCloudToImage: Failed to load config, using defaults");
        return convert(cloud, config);
    }

    return convert(cloud, config);
}

bool PointCloudToImage::saveImage(const cv::Mat& image, const QString& outputPath,
                                  const PointCloudImageTransform& transform) {
    bool imageSaved = saveImage(image, outputPath);

    if (imageSaved && transform.width > 0 && transform.height > 0) {
        saveTransform(transform, outputPath);
    }

    return imageSaved;
}

bool PointCloudToImage::saveImage(const cv::Mat& image, const QString& outputPath) {
    if (image.empty()) {
        LOG_ERROR("PointCloudToImage: Cannot save empty image");
        return false;
    }

    // 确保目录存在
    QFileInfo info(outputPath);
    QDir dir = info.dir();
    if (!dir.exists()) {
        dir.mkpath(".");
    }

    bool success = cv::imwrite(outputPath.toStdString(), image);
    if (success) {
        LOG_INFO("PointCloudToImage: Saved image to %s", outputPath.toStdString().c_str());
    } else {
        LOG_ERROR("PointCloudToImage: Failed to save image to %s", outputPath.toStdString().c_str());
    }
    return success;
}

cv::Vec3b PointCloudToImage::hsvToRgb(double h, double s, double v) {
    // OpenCV中H范围是0-180, S和V范围是0-255
    cv::Mat hsv(1, 1, CV_8UC3, cv::Scalar(static_cast<uchar>(h), static_cast<uchar>(s), static_cast<uchar>(v)));
    cv::Mat rgb;
    cv::cvtColor(hsv, rgb, cv::COLOR_HSV2RGB);

    cv::Vec3b result = rgb.at<cv::Vec3b>(0, 0);
    return result;
}

double PointCloudToImage::heightToHue(double z, double min_z, double max_z) {
    // 高度映射到色相 (0度=红 -> 120度=绿 -> 240度=蓝 -> 300度=紫)
    // min_z -> 紫色(300度), max_z -> 红色(0度)
    double t = (z - min_z) / (max_z - min_z);
    t = std::clamp(t, 0.0, 1.0);
    // 反转: 高->红(0), 低->紫(300)
    double hue = (1.0 - t) * 300.0;
    // 转换为OpenCV的H通道范围(0-180)
    return hue / 360.0 * 180.0;
}

int PointCloudToImage::densityToBrightness(int density, int min_brightness, int max_brightness) {
    // 使用对数映射使视觉效果更均匀
    double normalized = std::min(1.0, std::log(density + 1.0) / std::log(20.0));
    int brightness = static_cast<int>(min_brightness + normalized * (max_brightness - min_brightness));
    return brightness;
}

}  // namespace forklift_nav
