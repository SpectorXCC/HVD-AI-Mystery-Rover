# 小车红外热图

在小车的 RDK X5 上采集 MLX90640 热图。电脑连接小车热点后，浏览器打开 [红外热图预览](http://192.168.114.1:8080)。热图和温标约每 2 秒更新，多个标签页共享小车采集的最新一帧。服务仅在内存中保存这一帧。

## 启动和停止

在小车的 SSH 终端运行以下命令。首次部署或更新 `capture.c` 后编译一次。

```bash
cd /home/wheeltec/thermal-preview
cc -O2 -Wall -Wextra -I vendor capture.c vendor/MLX90640_API.c -lm -o mlx_read
```

每次使用时启动服务。终端看到 `Thermal preview at http://192.168.114.1:8080` 后即可打开网页。

```bash
cd /home/wheeltec/thermal-preview
python3 server.py
```

在该终端按 `Ctrl+C` 停止。需要关闭 SSH 终端同时继续预览时，可手动在后台启动，二者任选一种。

```bash
cd /home/wheeltec/thermal-preview
nohup python3 server.py > server.log 2>&1 < /dev/null &
echo $! > server.pid
```

查看后台进程 `ps -fp "$(cat /home/wheeltec/thermal-preview/server.pid)"`，列表显示 `python3 server.py` 时可用 `kill "$(cat /home/wheeltec/thermal-preview/server.pid)"` 停止。后台启动错误可在 `server.log` 查看。

## 看热图

- 页面刚打开时会等待第一帧。首帧到达后，最低温和最高温分别对应温标两端。各帧会按本帧温度范围重新着色，跨帧比较时看摄氏温度读数。
- 移动手掌观察暖区，温标随新帧一起更新。也可以打开第二个浏览器标签页同时查看。
- 读帧失败或浏览器断线时，页面保留上一帧并标为过期。连接和采集恢复后会继续更新。

采集程序使用 `/dev/i2c-5` 上的 `0x33`。如果页面持续等待或过期，先看服务终端的读帧错误，并确认没有另一个热成像节点在同时读取传感器。采集复用了 [Melexis 的 MLX90640 温度转换库](https://github.com/melexis/mlx90640-library)，许可证随 `vendor` 目录提供。

## 保存图像

首帧出现后，点击网页右上方的 **保存图像**。浏览器会把点击时的热图和对应的摄氏温标下载为 PNG，温标上端为最高温，下端为最低温。文件在浏览器的下载位置，文件名使用电脑上的保存时间，例如 `thermal-20261202-160530-125.png`。

断线时也可保存仍在页面上的最后一帧，图片右上角会标注「画面已过期」。
