/**
 * @copyright (C) 2017 Melexis N.V.
 *
 * Licensed under the Apache License, Version 2.0 (the "License").
 * See the LICENSE file for the license text.
 *
 * Modified for the RDK X5 port.
 */
#ifndef MLX90640_I2C_DRIVER_H_
#define MLX90640_I2C_DRIVER_H_

#include <cstdint>
#include <string>

#include <rclcpp/logger.hpp>

int MLX90640_I2CInit(rclcpp::Logger logger, const std::string & device, uint8_t address);
int MLX90640_I2CGeneralReset(rclcpp::Logger logger);
int MLX90640_I2CRead(
    rclcpp::Logger logger, uint8_t address, uint16_t start_address, uint16_t word_count,
    uint16_t * data);
int MLX90640_I2CWrite(rclcpp::Logger logger, uint8_t address, uint16_t reg, uint16_t data);
int MLX90640_I2CClose(rclcpp::Logger logger);

#endif
