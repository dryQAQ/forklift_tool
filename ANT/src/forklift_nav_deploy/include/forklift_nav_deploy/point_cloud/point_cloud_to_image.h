/**
 * @file point_cloud_to_image.h
 * @brief 点云转图片转换器 - 将3D点云转换为2D彩色图片
 */
#ifndef POINT_CLOUD_TO_IMAGE_H
#define POINT_CLOUD_TO_IMAGE_H

#include <QString>
#include <opencv2/opencv.hpp>
#include <sensor_msgs/PointCloud2.h>

namespace forklift_nav {

/**
 * @brief 点云转图片配置
 */
struct PointCloudToImageConfig {
    double resolution;       // 每个像素代表实际距离(m)
    int width;              // 图片宽度(像素)
    int height;             // 图片高度(像素)
    double origin_x;        // 原点X坐标(世界坐标)
    double origin_y;        // 原点Y坐标(世界坐标)
    double min_z;           // 最低高度(m) -> 紫色 (H=300)
    double max_z;           // 最高高度(m) -> 红色 (H=0)
    int min_brightness;     // 最小密度亮度
    int max_brightness;     // 最大密度亮度
    int bg_r;              // 背景色R
    int bg_g;              // 背景色G
    int bg_b;              // 背景色B

    // 地面去除配置
    bool floor_removal_enabled;  // 是否启用地面去除
    double floor_grid_size;      // 网格大小(米)
    double floor_height_threshold; // 高度阈值(米)

    PointCloudToImageConfig()
        : resolution(0.05),
          width(1920),
          height(1080),
          origin_x(0.0),
          origin_y(0.0),
          min_z(0.0),
          max_z(5.0),
          min_brightness(50),
          max_brightness(255),
          bg_r(255),
          bg_g(255),
          bg_b(255),
          floor_removal_enabled(false),
          floor_grid_size(1.0),
          floor_height_threshold(0.10) {}
};

/**
 * @brief 图像像素 xy 与 ROS 世界 xy 的转换关系
 *
 * 约定：
 * - image x 对应 world x
 * - image y 向下，world y 向上，因此做了 Y 轴翻转
 *
 * 正向映射：像素 -> 世界
 *   x_w = origin_x + p_x * resolution
 *   y_w = origin_y + (height - 1 - p_y) * resolution
 *
 * 逆向映射：世界 -> 像素
 *   p_x = int((x_w - origin_x) / resolution)
 *   p_y = height - 1 - int((y_w - origin_y) / resolution)
 *
 * 每个像素对应的世界范围：
 *   [x_w, x_w + resolution] x [y_w, y_w + resolution]
 */
struct PointCloudImageTransform {
    double origin_x;       // 图片左下角对应的世界 X
    double origin_y;       // 图片左下角对应的世界 Y
    double resolution;     // 每个像素代表的实际距离 (m/px)
    int width;             // 图片宽度
    int height;            // 图片高度

    PointCloudImageTransform()
        : origin_x(0.0),
          origin_y(0.0),
          resolution(0.05),
          width(1920),
          height(1080) {}
};

/**
 * @brief 点云转图片转换器
 *
 * 将sensor_msgs::PointCloud2格式的点云数据转换为2D彩色PNG图片：
 * - 高度(h_z)映射到HSV色相 -> RGB颜色
 * - 密度(单位像素内点数)映射到亮度值
 * - 支持YAML配置文件
 */
class PointCloudToImage {
public:
    /**
     * @brief 从YAML文件加载配置
     * @param yamlPath 配置文件路径
     * @param config 输出配置
     * @return 是否加载成功
     */
    static bool loadConfig(const QString& yamlPath, PointCloudToImageConfig& config);

    /**
     * @brief 将点云转换为图片
     * @param cloud 输入点云
     * @param config 转换配置
     * @param outTransform 输出本次转换的 xy 映射关系
     * @return 生成的图片(cv::Mat)
     */
    static cv::Mat convert(const sensor_msgs::PointCloud2::ConstPtr& cloud,
                           const PointCloudToImageConfig& config,
                           PointCloudImageTransform& outTransform);

    /**
     * @brief 将点云转换为图片
     * @param cloud 输入点云
     * @param config 转换配置
     * @return 生成的图片(cv::Mat)
     */
    static cv::Mat convert(const sensor_msgs::PointCloud2::ConstPtr& cloud,
                           const PointCloudToImageConfig& config);

    /**
     * @brief 将点云转换为图片(重载，使用默认配置)
     * @param cloud 输入点云
     * @return 生成的图片(cv::Mat)
     */
    static cv::Mat convert(const sensor_msgs::PointCloud2::ConstPtr& cloud);

    /**
     * @brief 保存图片到文件
     * @param image 输入图片
     * @param outputPath 输出路径
     * @param transform 可选的 xy 映射关系；若提供，将同时保存同名 _transform.yaml
     * @return 是否保存成功
     */
    static bool saveImage(const cv::Mat& image, const QString& outputPath);
    static bool saveImage(const cv::Mat& image, const QString& outputPath,
                          const PointCloudImageTransform& transform);

    /**
     * @brief 获取默认配置文件路径
     * @return 默认配置路径
     */
    static QString getDefaultConfigPath();

    /**
     * @brief 保存本次转换的 xy 映射关系
     * @param transform 实际使用的转换参数
     * @param outputPath 输出文件路径，通常与图片同名
     * @return 是否保存成功
     */
    static bool saveTransform(const PointCloudImageTransform& transform,
                              const QString& outputPath);

    /**
     * @brief 从转换文件加载 xy 映射关系
     * @param yamlPath 转换文件路径
     * @param transform 输出转换参数
     * @return 是否加载成功
     */
    static bool loadTransform(const QString& yamlPath, PointCloudImageTransform& transform);

private:
    /**
     * @brief HSV转RGB
     */
    static cv::Vec3b hsvToRgb(double h, double s, double v);

    /**
     * @brief 计算高度对应的色相值(0-300度)
     */
    static double heightToHue(double z, double min_z, double max_z);

    /**
     * @brief 计算密度对应的亮度值
     */
    static int densityToBrightness(int density, int min_brightness, int max_brightness);
};

}  // namespace forklift_nav

#endif  // POINT_CLOUD_TO_IMAGE_H
