# 工程结构说明
首先整个工程仍旧将所有代码放在User中,在User目录下进行分层:
    1.App:应用层代码,包含can通信,周期调度等任务(预计放iolink_master.c/.h,iolink_isdu.c/.h,iolink_app.c/.h);
    2.Bsp:硬件层代码,包含硬件驱动,外设初始化等(预计放iolink_bsp.c/.h,max14824_bsp.c/.h等);
    3.Config:放参数配置;
    4.Debug:调试相关代码;
    5.Protocol:协议相关代码,包含各种通信协议的实现等;
    6.Link:实现和iolink主站解耦,以后想换什么通信就换什么通信,加上去就行;
# App层说明
iolink_app.c/.h只管实例,HAL回调转发,主循环调度;
iolink_master.c/.h只管唤醒,初始化,状态机,重试等,不动寄存器;
iolink_isdu.c/.h只管ISDU,即参数的读写;
# Bsp层说明
iolink_bsp.c/.h只负责收发;
max14824_bsp.c/.h寄存器的读写,模式与驱动器的使能;
# Config层说明
参数配置;
# Debug层说明
嗯顾名思义;
# Protocol层说明
按M-sequence规则拼请求,也就是翻译;
# Link层说明
link.c/.h只调用;
can_link.c/.h才负责CAN的初始化,打包,发送,bus-off恢复;
usb??老大我不太会