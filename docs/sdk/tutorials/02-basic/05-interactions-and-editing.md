---
title: 基础功能 05：交互、绘制橡皮筋、编辑与测量
description: 全面演示导航开关、选择/悬停/框选、绘制橡皮筋、顶点编辑（含吸附）、平移与大地测距/测面
---

# 基础功能 05：交互、绘制橡皮筋、编辑与测量

- **阶段**：基础功能
- **核心头文件**：`maplite/interaction/Interaction.h`
- **对应示例**：`examples/03_interactions_edit/main.cpp`

---

## 1. 导航交互开关（Getter / Setter 配对）

```cpp
// 读取当前状态
const bool canPan = mapWidget->dragPanEnabled();
const bool canRotate = mapWidget->dragRotateEnabled();
const bool canWheel = mapWidget->wheelZoomEnabled();
Q_UNUSED(canPan); Q_UNUSED(canRotate); Q_UNUSED(canWheel);

// 设置状态（同步适用于 doubleClickZoom / keyboardPanZoom / inertia）
mapWidget->setDragPanEnabled(true);
mapWidget->setDragRotateEnabled(true);
mapWidget->setWheelZoomEnabled(true);
mapWidget->setDoubleClickZoomEnabled(true);
mapWidget->setKeyboardPanZoomEnabled(true);
mapWidget->setInertiaEnabled(true);
```

## 2. 注册并互斥管理 7 种交互

```cpp
// 前置条件：source 为已创建并绑定到 VectorLayer 的 maplite::source::VectorSource*
auto select = std::make_shared<maplite::SelectInteraction>();
select->setTolerancePx(6.0);

auto hover = std::make_shared<maplite::HoverInteraction>();
hover->setTolerancePx(6.0);

auto boxSelect = std::make_shared<maplite::BoxSelectInteraction>();
boxSelect->setMinDragPx(4.0);

auto drawPoly = std::make_shared<maplite::DrawInteraction>(source, maplite::DrawType::Polygon);
drawPoly->setFeatureStyle(myPolyStyle); // 绘制完成时应用

auto modify = std::make_shared<maplite::ModifyInteraction>(source);
modify->setTolerancePx(6.0);
modify->setSnapSource(source);      // 吸附到自身或其他矢量源
modify->setSnapTolerancePx(8.0);

auto translate = std::make_shared<maplite::TranslateInteraction>(source);

auto measure = std::make_shared<maplite::MeasureInteraction>();
measure->setMode(maplite::MeasureMode::Distance); // 或 Area
measure->setGeodesic(true);                       // 球面大地测量

const QVector<std::shared_ptr<maplite::Interaction>> all = {
    select, hover, boxSelect, drawPoly, modify, translate, measure
};
for (const auto& it : all) {
    it->setActive(false);
    mapWidget->map()->addInteraction(it);
}

// 互斥激活辅助函数：保证同一时刻只有一个工具响应鼠标
auto activateOnly = [all, mapWidget](const std::shared_ptr<maplite::Interaction>& target) {
    for (const auto& it : all) {
        it->setActive(it == target);
    }
    mapWidget->requestRender();
};

// 示例：立即激活“绘制多边形”模式（传入 nullptr 则切回普通浏览模式）
activateOnly(drawPoly);
```

## 3. 监听结果信号（使用 `weak_ptr` 避免循环引用）

> 若 lambda 按值捕获自身的 `shared_ptr`，移除交互后仍可能持续持有对象；推荐捕获 `std::weak_ptr` 并在回调内 `.lock()` 判空。

```cpp
std::weak_ptr<maplite::SelectInteraction> weakSelect = select;
QObject::connect(select.get(), &maplite::SelectInteraction::selectionChanged,
                 mapWidget, [weakSelect]() {
                     if (auto s = weakSelect.lock()) {
                         qDebug() << "选中要素数:" << s->selectedFeatures().size();
                     }
                 });

QObject::connect(drawPoly.get(), &maplite::DrawInteraction::drawEnd,
                 mapWidget, [](std::shared_ptr<maplite::Feature> f) {
                     qDebug() << "绘制完成:" << (f ? f->id() : QString());
                 });

QObject::connect(modify.get(), &maplite::ModifyInteraction::modifyEnd,
                 mapWidget, [](const QString& id) {
                     qDebug() << "顶点修改完成:" << id;
                 });

std::weak_ptr<maplite::MeasureInteraction> weakMeasure = measure;
QObject::connect(measure.get(), &maplite::MeasureInteraction::measureChanged,
                 mapWidget, [weakMeasure]() {
                     if (auto m = weakMeasure.lock(); m && m->hasResult()) {
                         qDebug() << "测量结果:" << m->resultText();
                     }
                 });
```

## 4. 操作快捷键说明

- **绘制 (`DrawInteraction`)**：单击加点、移动实时显示橡皮筋预览、双击或回车完成、`Esc` 取消。
- **测量 (`MeasureInteraction`)**：单击加点、双击或回车完成、`Backspace` 撤销上一点、`Esc` 取消。
- **框选 (`BoxSelectInteraction`)**：左键拖拽画框，按住 `Ctrl` 切换、按住 `Shift` 追加。
