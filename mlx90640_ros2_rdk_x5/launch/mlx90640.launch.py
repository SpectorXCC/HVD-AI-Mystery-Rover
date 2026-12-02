# Modified for the RDK X5 port.
from pathlib import Path

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node
from launch_ros.parameter_descriptions import ParameterValue


def generate_launch_description():
    config = Path(get_package_share_directory("mlx90640")) / "config" / "mlx90640_config.yaml"
    return LaunchDescription([
        DeclareLaunchArgument(
            "i2c_device",
            default_value="/dev/i2c-5",
            description="Linux I2C device corresponding to the connected header pins",
        ),
        DeclareLaunchArgument(
            "refresh_rate",
            default_value="4",
            description="Number of sensor subpages per second",
        ),
        Node(
            package="mlx90640",
            executable="mlx90640_node",
            name="mlx90640_node",
            output="screen",
            parameters=[
                str(config),
                {
                    "camera.i2c_device": ParameterValue(
                        LaunchConfiguration("i2c_device"), value_type=str
                    ),
                    "camera.refresh_rate": ParameterValue(
                        LaunchConfiguration("refresh_rate"), value_type=int
                    ),
                },
            ],
        ),
    ])
