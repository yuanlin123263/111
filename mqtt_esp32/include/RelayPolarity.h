#pragma once
// ============================================================
// 【文件归属】负责人：袁霖
// 继电器极性转换（纯逻辑，不依赖 Arduino / FreeRTOS）
//
// 为什么单独成一个文件：
//   DeviceController.h 依赖 <freertos/FreeRTOS.h>，在 PC 上编不过，
//   所以它的逻辑没法进 host 单测。而"逻辑开关 → GPIO 电平"这段转换
//   恰恰是最容易搞反、且搞反了会出真实事故（负载上电误通电）的部分。
//   抽成独立的 constexpr 函数后，可以在 PC 上用 4 行断言覆盖全部组合。
//
// 背景：市面继电器模块有两种触发方式
//   高电平触发（activeLow=false）：IN 给 HIGH 吸合，给 LOW 断开
//   低电平触发（activeLow=true ）：IN 给 LOW  吸合，给 HIGH 断开
//   带光耦隔离的模块多数是低电平触发（低电平抗干扰更好）。
//   搞反的后果不是"开关反了"这么简单——上电初始化的那一刻，
//   负载会被误通电（详见 DeviceController::begin 里的注释）。
// ============================================================

namespace relay {

// 逻辑开关 → 是否需要把引脚拉高
//   activeLow=false：开→true (HIGH)，关→false (LOW)
//   activeLow=true ：开→false (LOW)，关→true  (HIGH)
constexpr bool levelFor(bool logicalOn, bool activeLow)
{
    return activeLow ? !logicalOn : logicalOn;
}

} // namespace relay
