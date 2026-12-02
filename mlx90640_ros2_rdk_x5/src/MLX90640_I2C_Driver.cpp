// Modified for the RDK X5 port.
#include "mlx90640/MLX90640_I2C_Driver.h"

#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <rclcpp/logging.hpp>

#include "mlx90640/MLX90640_API.h"

namespace
{
int i2c_fd = -1;

int transfer(rclcpp::Logger logger, i2c_msg * messages, uint32_t count, int error)
{
    i2c_rdwr_ioctl_data transaction{messages, count};
    const int transferred = ioctl(i2c_fd, I2C_RDWR, &transaction);
    if (transferred == static_cast<int>(count)) {
        return MLX90640_NO_ERROR;
    }
    if (transferred < 0) {
        RCLCPP_DEBUG(logger, "I2C transfer: %s", std::strerror(errno));
    } else {
        RCLCPP_DEBUG(logger, "I2C transferred %d of %u messages", transferred, count);
    }
    return error;
}
}  // namespace

int MLX90640_I2CInit(rclcpp::Logger logger, const std::string & device, uint8_t address)
{
    MLX90640_I2CClose(logger);
    const int fd = open(device.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        RCLCPP_ERROR(logger, "Cannot open %s: %s", device.c_str(), std::strerror(errno));
        return -MLX90640_I2C_NACK_ERROR;
    }

    unsigned long functions = 0;
    if (ioctl(fd, I2C_FUNCS, &functions) < 0 || !(functions & I2C_FUNC_I2C)) {
        RCLCPP_ERROR(logger, "%s does not provide raw I2C transfers", device.c_str());
        close(fd);
        return -MLX90640_I2C_NACK_ERROR;
    }
    // Check that a kernel driver has not already claimed the address.
    if (ioctl(fd, I2C_SLAVE, static_cast<unsigned long>(address)) < 0) {
        RCLCPP_ERROR(logger, "%s address 0x%02x: %s", device.c_str(),
                     static_cast<unsigned int>(address), std::strerror(errno));
        close(fd);
        return -MLX90640_I2C_NACK_ERROR;
    }
    i2c_fd = fd;
    return MLX90640_NO_ERROR;
}

int MLX90640_I2CRead(
    rclcpp::Logger logger, uint8_t address, uint16_t start_address, uint16_t word_count,
    uint16_t * data)
{
    if (word_count == 0 || word_count > MLX90640_EEPROM_DUMP_NUM) {
        return -MLX90640_I2C_NACK_ERROR;
    }

    uint8_t reg[] = {
        static_cast<uint8_t>(start_address >> 8), static_cast<uint8_t>(start_address)};
    std::array<uint8_t, MLX90640_EEPROM_DUMP_NUM * 2> bytes;
    i2c_msg messages[] = {
        {address, 0, sizeof(reg), reg},
        {address, I2C_M_RD, static_cast<uint16_t>(word_count * 2), bytes.data()},
    };
    const int status = transfer(logger, messages, 2, -MLX90640_I2C_NACK_ERROR);
    if (status != MLX90640_NO_ERROR) {
        return status;
    }

    for (uint16_t i = 0; i < word_count; ++i) {
        data[i] = static_cast<uint16_t>((bytes[2 * i] << 8) | bytes[2 * i + 1]);
    }
    return MLX90640_NO_ERROR;
}

int MLX90640_I2CWrite(rclcpp::Logger logger, uint8_t address, uint16_t reg, uint16_t data)
{
    uint8_t bytes[] = {
        static_cast<uint8_t>(reg >> 8), static_cast<uint8_t>(reg),
        static_cast<uint8_t>(data >> 8), static_cast<uint8_t>(data),
    };
    i2c_msg message{address, 0, sizeof(bytes), bytes};
    return transfer(logger, &message, 1, -MLX90640_I2C_WRITE_ERROR);
}

int MLX90640_I2CGeneralReset(rclcpp::Logger logger)
{
    uint8_t command = 0x06;
    i2c_msg message{0, 0, 1, &command};
    return transfer(logger, &message, 1, -MLX90640_I2C_WRITE_ERROR);
}

int MLX90640_I2CClose(rclcpp::Logger logger)
{
    if (i2c_fd < 0) {
        return MLX90640_NO_ERROR;
    }

    const int fd = i2c_fd;
    i2c_fd = -1;
    if (close(fd) < 0) {
        RCLCPP_WARN(logger, "Could not close I2C device: %s", std::strerror(errno));
        return -MLX90640_I2C_NACK_ERROR;
    }
    return MLX90640_NO_ERROR;
}
