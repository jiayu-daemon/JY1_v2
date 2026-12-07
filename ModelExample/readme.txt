FreeModbus（https://github.com/cwalter-at/freemodbus）

定位：纯嵌入式从站库（RTU / ASCII / TCP slave），只做从站，状态机驱动。
modbus/ 是 BSD 许可的协议内核：mb.c 状态机入口；rtu/ 里 mbrtu.c 是 RTU 收发状态机、mbcrc.c 是 CRC；ascii/、tcp/ 是其他传输模式；functions/ 按功能码拆文件，如 mbfuncholding.c（03/06/10）、mbfunccoils.c（01/05/15）、mbfuncdisc.c、mbfuncinput.c、mbfuncdiag.c、mbfuncfile.c；include/ 集中放 mb.h、mbconfig.h、mbframe.h、mbport.h 等。
平台相关代码放在 demo/<平台>/port/，典型四个文件：portserial.c（串口）、porttimer.c（3.5 字符定时器）、portevent.c（事件）、port.h。这就是移植接口——内核完全不碰 MCU 寄存器。
demo/ 下有 AVR、LPC214X、MSP430、STM32_CMAKE、LINUX、WIN32 等几十个平台示例。
许可证分层：内核 BSD、port 层 LGPL、demo 层 GPL，商业产品要特别注意。