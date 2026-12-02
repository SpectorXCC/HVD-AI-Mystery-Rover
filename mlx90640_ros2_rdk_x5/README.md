# MLX90640 热成像驱动

适用于 RDK X5 上的 ROS 2 Humble 和 3.3 V 四线 I²C 版 MLX90640。每幅图像由两个子页组成，原生分辨率为 32×24。默认每秒刷新 4 个子页，稳定传输时约每秒输出 2 幅图。

| ROS 2 话题 | 内容 |
| --- | --- |
| `/thermal_image` | `sensor_msgs/msg/Image`，`32FC1`，每像素为摄氏温度 |
| `/thermal_image_view` | `sensor_msgs/msg/Image`，`rgb8`，用于 RViz2 预览，默认色标为 15–45 °C |
| `/average_temperature` | `std_msgs/msg/Float32`，沿用上游行为，数值为传感器芯片的环境温度 |

## 1. 接线并确认 I²C

小车断电后接线。按模组丝印确认引脚，用 3.3 V 给传感器供电，并确认 SDA、SCL 上拉至 3.3 V。

| 模组引脚 | RDK X5 40 针排针的物理编号 |
| --- | --- |
| 3V3 或适配 3.3 V 的 VCC | 1 |
| GND | 6 |
| SDA | 3（I²C5） |
| SCL | 5（I²C5） |

排针 3/5 与 UART3 复用。若底盘使用 UART3，先核对排针 27/28 可用于 I²C0，再考虑用这组引脚，其中 27 为 SDA、28 为 SCL。

接好后在小车 SSH 终端列出总线。使用物理引脚对应的 Linux 总线编号，以下命令以 I²C5 为例。第二条命令从默认地址 `0x33` 读取一个 EEPROM 字，不改写 EEPROM。

```bash
i2cdetect -l
i2ctransfer -y 5 w2@0x33 0x24 0x07 r2
```

读到两个十六进制字节说明传感器已响应。命令缺失时可安装 `i2c-tools`。若报 `Permission denied`，用 `ls -l /dev/i2c-5` 和 `id -nG` 核对设备权限。设备属于 `i2c` 组时，可将运行用户加入该组并重新登录 SSH。

- [RDK X5 排针及复用说明](https://d-robotics.github.io/rdk_x_doc/en/Basic_Application/01_40pin_user_sample/40pin_define/)
- [RDK X5 I²C 总线说明](https://d-robotics.github.io/rdk_x_doc/en/Basic_Application/01_40pin_user_sample/i2c/)
- [Melexis MLX90640 数据手册](https://www.melexis.com/en/documents/documentation/datasheets/datasheet-mlx90640)

## 2. 上传、编译和启动

Windows 连上小车热点后，在本地仓库根目录 `infrared-camera` 打开 PowerShell。从当前源码生成压缩包，再上传到小车。

```powershell
tar -czf .\mlx90640_ros2_rdk_x5.tar.gz mlx90640_ros2_rdk_x5
scp .\mlx90640_ros2_rdk_x5.tar.gz RDK-X5:~/
ssh RDK-X5
```

在小车 SSH 终端执行以下命令。驱动构建在独立的 `~/thermal_ws` 内。以下使用小车已有的 Wheeltec 工作空间加载 Humble 环境。

```bash
source ~/wheeltec_ros2/install/setup.bash
mkdir -p ~/thermal_ws/src
tar -xzf ~/mlx90640_ros2_rdk_x5.tar.gz -C ~/thermal_ws/src
cd ~/thermal_ws
colcon build --packages-select mlx90640 --cmake-args -DCMAKE_BUILD_TYPE=Release
source install/local_setup.bash
ros2 launch mlx90640 mlx90640.launch.py
```

单独在一台 RDK X5 上测试时，可用 `source /opt/tros/humble/setup.bash` 加载 Humble。若使用 I²C0，且设备节点确认为 `/dev/i2c-0`，在启动命令末尾添加 `i2c_device:=/dev/i2c-0`。若总线带宽不足并频繁丢页，可先添加 `refresh_rate:=2`，再测稳定帧率。

运行参数 `camera.emissivity`、`camera.ambient_temperature`、`camera.view_min_c` 和 `camera.view_max_c` 在 `config/mlx90640_config.yaml` 设置。其中 `camera.ambient_temperature` 是用于温度计算的反射表观温度，沿用上游参数名。更新配置后重新运行构建和启动命令。

## 3. 看图和录制

在另一个小车 SSH 终端执行以下命令。

```bash
source ~/wheeltec_ros2/install/setup.bash
ros2 topic list -t
ros2 topic hz /thermal_image
```

用已有的 Humble RViz2 添加 **Image** 显示并选择 `/thermal_image_view`。若在板端能收到而虚拟机看不到，确认启动驱动的终端和 RViz2 两端采用小车操作说明中的 ROS 域和 Fast DDS 网络配置。

首次联调可把手移入镜头视野，观察伪彩图是否出现随手移动的热区。若要保存逐像素温度，在采集终端运行 `ros2 bag record -o thermal_run /thermal_image`。

## 上游来源

基于 [neochaos42/mlx90640_ros](https://github.com/neochaos42/mlx90640_ros/tree/2b4d91e5e886c1c933a403ac4e0f71415d9a2096)，保留 Melexis 的温度补偿算法及 Apache 2.0 许可。适配修改了 Linux I²C 读写、子页采集与合帧、可视化话题和启动配置。
