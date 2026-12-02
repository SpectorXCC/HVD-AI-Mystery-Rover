# RDK X5 红外热成像

这个仓库包含巡检车上 MLX90640 红外摄像头的两套工具。

- [热图网页与 PNG 保存](thermal-preview/README.md)。在小车热点上用浏览器查看热图，点击「保存图像」下载当前画面。
- [ROS 2 Humble 红外驱动](mlx90640_ros2_rdk_x5/README.md)。通过 ROS 2 发布逐像素温度和预览图，可在 RViz2 查看或用 rosbag 录制。

两套工具都直接读取同一个传感器。在车上按用途启动其中一套。
