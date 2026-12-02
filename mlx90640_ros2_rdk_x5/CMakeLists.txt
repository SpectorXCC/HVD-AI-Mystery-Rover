# Modified for the RDK X5 port.
cmake_minimum_required(VERSION 3.8)
project(mlx90640)

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(std_msgs REQUIRED)

add_executable(mlx90640_node
  src/MLX90640_node.cpp
  src/MLX90640_I2C_Driver.cpp
  src/MLX90640_API.cpp
)
target_compile_features(mlx90640_node PRIVATE cxx_std_17)
target_include_directories(mlx90640_node PRIVATE include)
ament_target_dependencies(mlx90640_node rclcpp sensor_msgs std_msgs)

install(TARGETS mlx90640_node DESTINATION lib/${PROJECT_NAME})
install(DIRECTORY launch config DESTINATION share/${PROJECT_NAME})

ament_package()
