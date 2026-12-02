#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <math.h>
#include <stdio.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "MLX90640_I2C_Driver.h"

static int bus_fd;

void MLX90640_I2CInit(void) {}
void MLX90640_I2CFreqSet(int frequency) { (void)frequency; }
int MLX90640_I2CGeneralReset(void) { return -1; }

int MLX90640_I2CRead(uint8_t address, uint16_t reg, uint16_t count, uint16_t *words)
{
    uint8_t reg_bytes[] = {reg >> 8, reg & 0xff};
    uint8_t bytes[2 * count];
    struct i2c_msg messages[] = {
        {.addr = address, .len = 2, .buf = reg_bytes},
        {.addr = address, .flags = I2C_M_RD, .len = 2 * count, .buf = bytes}
    };
    struct i2c_rdwr_ioctl_data transaction = {messages, 2};
    if (ioctl(bus_fd, I2C_RDWR, &transaction) != 2) {
        perror("I2C read");
        return -1;
    }
    for (unsigned i = 0; i < count; ++i) {
        words[i] = ((uint16_t)bytes[2 * i] << 8) | bytes[2 * i + 1];
    }
    return 0;
}

int MLX90640_I2CWrite(uint8_t address, uint16_t reg, uint16_t value)
{
    // The preview only acknowledges frames. It leaves the control register alone.
    if (reg != 0x8000) {
        return -1;
    }
    uint8_t bytes[] = {reg >> 8, reg & 0xff, value >> 8, value & 0xff};
    struct i2c_msg msg = {.addr = address, .len = 4, .buf = bytes};
    struct i2c_rdwr_ioctl_data transaction = {&msg, 1};
    if (ioctl(bus_fd, I2C_RDWR, &transaction) != 1) {
        perror("I2C acknowledge");
        return -1;
    }
    return 0;
}

int main(void)
{
    const uint8_t address = 0x33;
    uint16_t eeprom[832], frame[834];
    paramsMLX90640 params;
    float image[768];
    int pages = 0;

    bus_fd = open("/dev/i2c-5", O_RDWR | O_CLOEXEC);
    if (bus_fd < 0) {
        perror("/dev/i2c-5");
        return 1;
    }
    if (flock(bus_fd, LOCK_EX | LOCK_NB) < 0) {
        perror("Lock /dev/i2c-5");
        return 1;
    }
    if (MLX90640_DumpEE(address, eeprom) || MLX90640_ExtractParameters(eeprom, &params)) {
        fputs("Cannot read or interpret sensor calibration\n", stderr);
        return 2;
    }
    for (int i = 0; i < 768; ++i) {
        image[i] = NAN;
    }
    for (int attempt = 0; attempt < 10 && pages != 3; ++attempt) {
        int result = MLX90640_GetFrameData(address, frame);
        if (result != 0 && result != 1) {
            fprintf(stderr, "Frame read: %d\n", result);
            continue;
        }
        float ambient = MLX90640_GetTa(frame, &params);
        MLX90640_CalculateTo(frame, &params, 0.95f, ambient - 8.0f, image);
        pages |= 1 << result;
    }
    if (pages != 3) {
        fputs("Incomplete frame\n", stderr);
        return 3;
    }
    int mode = (frame[832] & 0x1000) != 0;
    MLX90640_BadPixelsCorrection(params.brokenPixels, image, mode, &params);
    MLX90640_BadPixelsCorrection(params.outlierPixels, image, mode, &params);
    for (int i = 0; i < 768; ++i) {
        if (!isfinite(image[i])) {
            fputs("Non-finite temperature\n", stderr);
            return 4;
        }
    }
    for (int i = 0; i < 768; i += 8) {
        printf("PIX %03d", i);
        for (int j = 0; j < 8; ++j) {
            printf(" %.2f", image[i + j]);
        }
        putchar('\n');
    }
    close(bus_fd);
    return 0;
}
