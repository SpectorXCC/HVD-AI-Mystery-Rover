// Modified for the RDK X5 port.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/image_encodings.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <std_msgs/msg/float32.hpp>

#include "mlx90640/MLX90640_API.h"
#include "mlx90640/MLX90640_I2C_Driver.h"

namespace
{
using SteadyClock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr std::array<int64_t, 7> refresh_rates_hz{1, 2, 4, 8, 16, 32, 64};
constexpr std::array<std::array<uint8_t, 3>, 4> palette{{
    {20, 12, 48}, {118, 37, 112}, {234, 103, 41}, {255, 243, 154},
}};

static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
}  // namespace

class MLX90640Node : public rclcpp::Node
{
public:
    MLX90640Node() : Node("mlx90640_node")
    {
        const auto device = declare_parameter<std::string>("camera.i2c_device", "/dev/i2c-5");
        const auto address = declare_parameter<int64_t>("camera.i2c_address", 0x33);
        const auto refresh_hz = declare_parameter<int64_t>("camera.refresh_rate", 4);
        const double emissivity = declare_parameter<double>("camera.emissivity", 0.95);
        const double reflected_c = declare_parameter<double>("camera.ambient_temperature", 23.0);
        frame_id_ = declare_parameter<std::string>("camera.frame_id", "thermal_camera");
        view_min_c_ = declare_parameter<double>("camera.view_min_c", 15.0);
        view_max_c_ = declare_parameter<double>("camera.view_max_c", 45.0);

        if (device.empty() || address < 0x08 || address > 0x77) {
            throw std::invalid_argument("Set camera.i2c_device and a 7-bit camera.i2c_address");
        }
        const auto rate = std::find(refresh_rates_hz.begin(), refresh_rates_hz.end(), refresh_hz);
        if (rate == refresh_rates_hz.end()) {
            throw std::invalid_argument("camera.refresh_rate must be 1, 2, 4, 8, 16, 32 or 64 Hz");
        }
        if (!(emissivity > 0.0 && emissivity <= 1.0) ||
            !std::isfinite(reflected_c) || reflected_c <= -273.15 ||
            reflected_c > std::numeric_limits<float>::max())
        {
            throw std::invalid_argument("Invalid emissivity or reflected temperature");
        }
        const double view_span_c = view_max_c_ - view_min_c_;
        if (!(view_span_c > 0.0) || !std::isfinite(view_span_c)) {
            throw std::invalid_argument("camera.view_max_c must be greater than camera.view_min_c");
        }

        address_ = static_cast<uint8_t>(address);
        emissivity_ = static_cast<float>(emissivity);
        reflected_c_ = static_cast<float>(reflected_c);
        max_pair_gap_ = std::chrono::milliseconds(2000 / refresh_hz);
        const auto rate_code = static_cast<uint8_t>(rate - refresh_rates_hz.begin() + 1);
        initialize_sensor(device, rate_code);

        image_pub_ = create_publisher<sensor_msgs::msg::Image>("thermal_image", 10);
        view_pub_ = create_publisher<sensor_msgs::msg::Image>("thermal_image_view", 10);
        ambient_pub_ = create_publisher<std_msgs::msg::Float32>("average_temperature", 10);
        timer_ = create_wall_timer(10ms, [this]() { capture_subpage(); });
        RCLCPP_INFO(get_logger(), "MLX90640 on %s (0x%02x), %d subpages/s",
                    device.c_str(), static_cast<unsigned int>(address_), static_cast<int>(refresh_hz));
    }

private:
    void initialize_sensor(const std::string & device, uint8_t rate_code)
    {
        const auto logger = get_logger();
        if (MLX90640_I2CInit(logger, device, address_) != MLX90640_NO_ERROR) {
            throw std::runtime_error("I2C initialization failed");
        }
        std::array<uint16_t, MLX90640_EEPROM_DUMP_NUM> eeprom{};
        if (MLX90640_DumpEE(address_, eeprom.data(), logger) != MLX90640_NO_ERROR) {
            throw std::runtime_error("Cannot read MLX90640 EEPROM. Check wiring and address");
        }
        const int status = MLX90640_ExtractParameters(eeprom.data(), &calibration_);
        if (status != MLX90640_NO_ERROR) {
            throw std::runtime_error("MLX90640 calibration failed: " + std::to_string(status));
        }
        if (MLX90640_SetRefreshRate(address_, rate_code, logger) != MLX90640_NO_ERROR ||
            MLX90640_GetRefreshRate(address_, logger) != rate_code)
        {
            throw std::runtime_error("Could not set the MLX90640 refresh rate");
        }
    }

    void capture_subpage()
    {
        const auto logger = get_logger();
        const int subpage = MLX90640_GetFrameData(address_, frame_data_.data(), logger);
        const auto captured_at = SteadyClock::now();
        if (subpage < 0) {
            pending_subpage_ = -1;
            RCLCPP_WARN_THROTTLE(logger, *get_clock(), 5000, "MLX90640 read failed (%d)", subpage);
            return;
        }
        if (captured_at - last_image_at_ > 3s) {
            RCLCPP_WARN_THROTTLE(logger, *get_clock(), 5000, "Waiting for two valid MLX90640 subpages");
        }
        if (subpage == MLX90640_NO_NEW_FRAME) {
            return;
        }

        const uint16_t control = frame_data_[MLX90640_FRAME_CONTROL_INDEX];
        const bool have_pair = pending_subpage_ >= 0 && pending_subpage_ != subpage &&
            pending_control_ == control && captured_at - pending_at_ <= max_pair_gap_;
        if (!have_pair) {
            temperatures_.fill(std::numeric_limits<float>::quiet_NaN());
        }
        // The compensation routine populates only the pixels that belong to this subpage.
        MLX90640_CalculateTo(
            frame_data_.data(), &calibration_, emissivity_, reflected_c_, temperatures_.data());
        if (!have_pair) {
            pending_subpage_ = subpage;
            pending_control_ = control;
            pending_at_ = captured_at;
            return;
        }

        pending_subpage_ = -1;
        const int chess_mode = (control & MLX90640_CTRL_MEAS_MODE_MASK) != 0;
        MLX90640_BadPixelsCorrection(
            calibration_.brokenPixels, temperatures_.data(), chess_mode, &calibration_);
        MLX90640_BadPixelsCorrection(
            calibration_.outlierPixels, temperatures_.data(), chess_mode, &calibration_);
        if (!std::all_of(temperatures_.begin(), temperatures_.end(),
                         [](float celsius) { return std::isfinite(celsius); }))
        {
            RCLCPP_WARN_THROTTLE(logger, *get_clock(), 5000, "Invalid MLX90640 pixel temperatures");
            return;
        }
        publish_image();
        last_image_at_ = captured_at;
    }

    void publish_image()
    {
        sensor_msgs::msg::Image thermal;
        thermal.header.stamp = now();
        thermal.header.frame_id = frame_id_;
        thermal.height = MLX90640_LINE_NUM;
        thermal.width = MLX90640_COLUMN_NUM;
        thermal.encoding = sensor_msgs::image_encodings::TYPE_32FC1;
        const uint16_t byte_order = 1;
        thermal.is_bigendian = *reinterpret_cast<const unsigned char *>(&byte_order) == 0;
        thermal.step = thermal.width * sizeof(float);
        thermal.data.resize(thermal.step * thermal.height);
        std::memcpy(thermal.data.data(), temperatures_.data(), thermal.data.size());

        sensor_msgs::msg::Image view;
        view.header = thermal.header;
        view.height = thermal.height;
        view.width = thermal.width;
        view.encoding = sensor_msgs::image_encodings::RGB8;
        view.step = view.width * 3;
        view.data.resize(view.step * view.height);
        for (std::size_t pixel = 0; pixel < temperatures_.size(); ++pixel) {
            const double normalized = std::clamp(
                (temperatures_[pixel] - view_min_c_) / (view_max_c_ - view_min_c_), 0.0, 1.0);
            const double level = normalized * (palette.size() - 1);
            const auto lower = std::min(static_cast<std::size_t>(level), palette.size() - 2);
            const double fraction = level - lower;
            for (std::size_t channel = 0; channel < 3; ++channel) {
                view.data[3 * pixel + channel] = static_cast<uint8_t>(std::lround(
                    palette[lower][channel] + fraction *
                    (palette[lower + 1][channel] - palette[lower][channel])));
            }
        }

        std_msgs::msg::Float32 ambient;
        // Preserve the upstream topic's sensor ambient-temperature value.
        ambient.data = MLX90640_GetTa(frame_data_.data(), &calibration_);
        image_pub_->publish(thermal);
        view_pub_->publish(view);
        ambient_pub_->publish(ambient);
    }

    uint8_t address_{0x33};
    float emissivity_{0.95f};
    float reflected_c_{23.0f};
    std::string frame_id_;
    double view_min_c_{15.0};
    double view_max_c_{45.0};
    std::chrono::milliseconds max_pair_gap_{500};
    paramsMLX90640 calibration_{};
    std::array<uint16_t, MLX90640_FRAME_NUM> frame_data_{};
    std::array<float, MLX90640_PIXEL_NUM> temperatures_{};
    int pending_subpage_{-1};
    uint16_t pending_control_{0};
    SteadyClock::time_point pending_at_{};
    SteadyClock::time_point last_image_at_{SteadyClock::now()};

    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr image_pub_;
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr view_pub_;
    rclcpp::Publisher<std_msgs::msg::Float32>::SharedPtr ambient_pub_;
    rclcpp::TimerBase::SharedPtr timer_;
};

int main(int argc, char ** argv)
{
    rclcpp::init(argc, argv);
    const auto logger = rclcpp::get_logger("mlx90640_node");
    int status = 0;
    try {
        rclcpp::spin(std::make_shared<MLX90640Node>());
    } catch (const std::exception & error) {
        RCLCPP_ERROR(logger, "%s", error.what());
        status = 1;
    }
    MLX90640_I2CClose(logger);
    rclcpp::shutdown();
    return status;
}
