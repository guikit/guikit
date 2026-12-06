#pragma once

#include "guikit/engine/node.hpp"
#include "guikit/engine/solver.hpp"

namespace guikit {

using detail::ArrangeFunc;
using detail::GetNodeContentClipRect;
using detail::GetNodeFrameInset;
using detail::GetNodeInnerBorderRect;
using detail::GridData;
using detail::HasNodeContainerFrame;
using detail::MeasureFunc;
using detail::Node;
using detail::NodeCategory;
using detail::NodeLocalTransform;
using detail::NodeSpace;
using detail::NodeType;
using detail::PanelHooks;
using detail::RenderFunc;
using detail::ScrollData;
using detail::Solver;
namespace dock_flags = detail::dock_flags;

} // namespace guikit
