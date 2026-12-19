#include "guikit/surfaces/dock_area.hpp"
#include "keel/format.h"
#include "keel/math.h"

namespace guikit {

// ==============================================================================
// DockLayout — Pure Declarative Binary Split Tree, Floating Cards & Codec
// ==============================================================================

namespace {

constexpr keel::f32 kMinSplitRatio = 0.05f;
constexpr keel::f32 kMaxSplitRatio = 0.95f;
constexpr keel::f32 kFloatMinWidthDp = 160.0f;
constexpr keel::f32 kFloatMinHeightDp = 110.0f;

[[nodiscard]] constexpr keel::f32 ClampRatio(keel::f32 r) noexcept {
    if (!(r >= 0.0f && r <= 1.0f)) {
        return 0.5f;
    }
    return keel::clamp(r, kMinSplitRatio, kMaxSplitRatio);
}

[[nodiscard]] bool IsAsciiWhitespace(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

void AppendCompactFloat(keel::String& out, keel::f32 v) {
    // Round to 3 decimal places for clean human-readable output, trimming trailing zeros
    const keel::f32 rounded = keel::round(v * 1000.0f) * 0.001f;
    keel::String tmp = keel::format("{:.3f}", rounded);
    while (tmp.size() > 1u && tmp.back() == '0') {
        tmp.pop_back();
    }
    if (!tmp.empty() && tmp.back() == '.') {
        tmp.pop_back();
    }
    if (tmp == "-0") {
        out.append("0");
    } else {
        out.append(tmp.as_ref());
    }
}

[[nodiscard]] keel::usize CountSubtreePanelsRec(
    keel::ArrayRef<DockNode> nodes,
    keel::u32 idx,
    keel::u32 depth = 0u
) noexcept {
    if (idx >= nodes.size() || depth > 64u) return 0u;
    const DockNode& n = nodes[idx];
    if (n.kind == DockNodeKind::Tabs) {
        return n.placeholder ? 0u : n.panelIds.size();
    }
    return CountSubtreePanelsRec(nodes, n.first, depth + 1u) +
           CountSubtreePanelsRec(nodes, n.second, depth + 1u);
}

[[nodiscard]] bool IsNodeInSubtreeRec(
    keel::ArrayRef<DockNode> nodes,
    keel::u32 rootIdx,
    keel::u32 targetIdx,
    keel::u32 depth = 0u
) noexcept {
    if (rootIdx >= nodes.size() || depth > 64u) return false;
    if (rootIdx == targetIdx) return true;
    const DockNode& n = nodes[rootIdx];
    if (n.kind != DockNodeKind::Split) return false;
    return IsNodeInSubtreeRec(nodes, n.first, targetIdx, depth + 1u) ||
           IsNodeInSubtreeRec(nodes, n.second, targetIdx, depth + 1u);
}

[[nodiscard]] keel::u32 FindFirstRealTabRec(
    keel::ArrayRef<DockNode> nodes,
    keel::u32 idx,
    keel::u32 depth = 0u
) noexcept {
    if (idx >= nodes.size() || depth > 64u) return kDockInvalidNode;
    const DockNode& n = nodes[idx];
    if (n.kind == DockNodeKind::Tabs) {
        return (!n.placeholder && !n.panelIds.empty()) ? idx : kDockInvalidNode;
    }
    const keel::u32 fromFirst = FindFirstRealTabRec(nodes, n.first, depth + 1u);
    if (fromFirst != kDockInvalidNode) return fromFirst;
    return FindFirstRealTabRec(nodes, n.second, depth + 1u);
}

void CollectSubtreePanelsExceptRec(
    keel::ArrayRef<DockNode> nodes,
    keel::u32 idx,
    keel::StringRef excludeId,
    keel::SmallArray<DockPanelId, 16>& outPanels,
    keel::u32 depth = 0u
) {
    if (idx >= nodes.size() || depth > 64u) return;
    const DockNode& n = nodes[idx];
    if (n.kind == DockNodeKind::Tabs) {
        if (n.placeholder) return;
        for (const auto& pid : n.panelIds) {
            if (pid.as_ref() != excludeId) {
                outPanels.push_back(pid);
            }
        }
        return;
    }
    CollectSubtreePanelsExceptRec(nodes, n.first, excludeId, outPanels, depth + 1u);
    CollectSubtreePanelsExceptRec(nodes, n.second, excludeId, outPanels, depth + 1u);
}

void SerializeNodeRecursive(const DockLayout& layout, keel::u32 idx, keel::String& out) {
    const auto nodes = layout.Nodes();
    if (idx >= nodes.size()) return;
    const DockNode& n = nodes[idx];
    if (n.kind == DockNodeKind::Tabs) {
        if (n.placeholder || n.panelIds.empty()) return;
        out.append(n.collapsed ? "TC(" : "T(");
        out.append(keel::format("{}", n.activeTab).as_ref());
        out.push_back(';');
        for (keel::usize i = 0; i < n.panelIds.size(); ++i) {
            if (i > 0) out.push_back(',');
            out.append(n.panelIds[i].as_ref());
        }
        out.push_back(')');
    } else {
        const bool firstHas = CountSubtreePanelsRec(nodes, n.first) > 0u;
        const bool secondHas = CountSubtreePanelsRec(nodes, n.second) > 0u;
        if (!firstHas && !secondHas) {
            return;
        }
        if (firstHas && !secondHas) {
            SerializeNodeRecursive(layout, n.first, out);
            return;
        }
        if (!firstHas && secondHas) {
            SerializeNodeRecursive(layout, n.second, out);
            return;
        }
        out.push_back(n.orientation == Orientation::Horizontal ? 'H' : 'V');
        if (n.collapsed) {
            out.push_back('C');
        }
        out.push_back('(');
        AppendCompactFloat(out, ClampRatio(n.ratio));
        out.push_back(',');
        SerializeNodeRecursive(layout, n.first, out);
        out.push_back(',');
        SerializeNodeRecursive(layout, n.second, out);
        out.push_back(')');
    }
}

[[nodiscard]] bool IsSubtreeCollapsedRec(
    keel::ArrayRef<DockNode> nodes,
    keel::u32 idx,
    keel::u32 depth = 0u
) noexcept {
    if (idx >= nodes.size() || depth > 64u) return false;
    const DockNode& n = nodes[idx];
    if (n.collapsed) return true;
    if (n.kind == DockNodeKind::Tabs) return false;
    return IsSubtreeCollapsedRec(nodes, n.first, depth + 1u) &&
           IsSubtreeCollapsedRec(nodes, n.second, depth + 1u);
}

[[nodiscard]] bool HasExpandedTabOutside(
    keel::ArrayRef<DockNode> nodes,
    keel::u32 idx,
    keel::u32 excludeIdx,
    keel::u32 depth = 0u
) noexcept {
    if (idx >= nodes.size() || depth > 64u || idx == excludeIdx) return false;
    const DockNode& n = nodes[idx];
    if (n.collapsed) return false;
    if (n.kind == DockNodeKind::Tabs) return !n.placeholder && !n.panelIds.empty();
    return HasExpandedTabOutside(nodes, n.first, excludeIdx, depth + 1u) ||
           HasExpandedTabOutside(nodes, n.second, excludeIdx, depth + 1u);
}

bool ClearSubtreeCollapsedRec(
    keel::Array<DockNode>& nodes,
    keel::u32 idx,
    keel::u32 depth = 0u
) noexcept {
    if (idx >= nodes.size() || depth > 64u) return false;
    DockNode& n = nodes[idx];
    bool changed = false;
    if (n.collapsed) {
        n.collapsed = false;
        changed = true;
    }
    if (n.kind == DockNodeKind::Split) {
        changed = ClearSubtreeCollapsedRec(nodes, n.first, depth + 1u) || changed;
        changed = ClearSubtreeCollapsedRec(nodes, n.second, depth + 1u) || changed;
    }
    return changed;
}

class LayoutParser {
public:
    explicit LayoutParser(keel::StringRef src) noexcept : m_src(src) {}

    bool Parse(
        keel::Array<DockNode>& outNodes,
        keel::u32& outRoot,
        keel::Array<DockFloatCard>& outFloating
    ) {
        SkipWs();
        if (AtEnd()) return false;

        if (Peek() == 'D' && m_pos + 2u < m_src.size() && m_src[m_pos + 1u] == '2' && m_src[m_pos + 2u] == '(') {
            m_pos += 3u;
            SkipWs();
            if (!AtEnd() && Peek() != ';' && Peek() != ')') {
                if (!ParseTreeNode(outNodes, outRoot)) return false;
            }
            SkipWs();
            while (!AtEnd() && Peek() == ';') {
                ++m_pos;
                SkipWs();
                if (!ParseFloatCard(outFloating)) return false;
                SkipWs();
            }
            if (!Consume(')')) return false;
        } else {
            if (!ParseTreeNode(outNodes, outRoot)) return false;
        }

        SkipWs();
        if (!AtEnd()) return false;
        return (outRoot != kDockInvalidNode) || !outFloating.empty();
    }

private:
    [[nodiscard]] bool AtEnd() const noexcept { return m_pos >= m_src.size(); }
    [[nodiscard]] char Peek() const noexcept { return AtEnd() ? '\0' : m_src[m_pos]; }

    void SkipWs() noexcept {
        while (!AtEnd() && IsAsciiWhitespace(m_src[m_pos])) {
            ++m_pos;
        }
    }

    bool Consume(char ch) noexcept {
        SkipWs();
        if (AtEnd() || m_src[m_pos] != ch) return false;
        ++m_pos;
        return true;
    }

    bool SeenPanel(keel::StringRef id) const noexcept {
        for (const auto& s : m_seenIds) {
            if (s.as_ref() == id) return true;
        }
        return false;
    }

    bool RegisterPanel(keel::StringRef id) {
        if (!DockLayout::IsValidPanelId(id) || SeenPanel(id)) {
            return false;
        }
        m_seenIds.push_back(DockPanelId(id));
        return true;
    }

    bool ParseUsize(keel::usize& outVal) noexcept {
        SkipWs();
        if (AtEnd() || m_src[m_pos] < '0' || m_src[m_pos] > '9') return false;
        keel::usize val = 0u;
        keel::usize digits = 0u;
        while (!AtEnd() && m_src[m_pos] >= '0' && m_src[m_pos] <= '9') {
            if (digits > 10u) return false;
            val = val * 10u + keel::as<keel::usize>(m_src[m_pos] - '0');
            ++m_pos;
            ++digits;
        }
        outVal = val;
        return digits > 0u;
    }

    bool ParseFloat(keel::f32& outVal) noexcept {
        SkipWs();
        if (AtEnd()) return false;
        const keel::usize start = m_pos;
        bool neg = false;
        if (m_src[m_pos] == '-') {
            neg = true;
            ++m_pos;
        } else if (m_src[m_pos] == '+') {
            ++m_pos;
        }
        keel::f64 intPart = 0.0;
        keel::usize intDigits = 0u;
        while (!AtEnd() && m_src[m_pos] >= '0' && m_src[m_pos] <= '9') {
            intPart = intPart * 10.0 + keel::as<keel::f64>(m_src[m_pos] - '0');
            ++m_pos;
            ++intDigits;
        }
        keel::f64 fracPart = 0.0;
        keel::f64 fracScale = 0.1;
        keel::usize fracDigits = 0u;
        if (!AtEnd() && m_src[m_pos] == '.') {
            ++m_pos;
            while (!AtEnd() && m_src[m_pos] >= '0' && m_src[m_pos] <= '9') {
                fracPart += keel::as<keel::f64>(m_src[m_pos] - '0') * fracScale;
                fracScale *= 0.1;
                ++m_pos;
                ++fracDigits;
            }
        }
        if (intDigits == 0u && fracDigits == 0u) {
            m_pos = start;
            return false;
        }
        const keel::f64 combined = neg ? -(intPart + fracPart) : (intPart + fracPart);
        if (!keel::is_finite(combined)) return false;
        outVal = keel::as<keel::f32>(combined);
        return true;
    }

    bool ParsePanelId(DockPanelId& outId) noexcept {
        SkipWs();
        const keel::usize start = m_pos;
        while (!AtEnd()) {
            const char c = m_src[m_pos];
            if (c == ',' || c == ';' || c == ')' || c == '(') break;
            ++m_pos;
        }
        const keel::StringRef raw = m_src.substr(start, m_pos - start).trim();
        if (!DockLayout::IsValidPanelId(raw)) return false;
        outId = DockPanelId(raw);
        return true;
    }

    bool ParseTreeNode(keel::Array<DockNode>& outNodes, keel::u32& outIdx, keel::u32 depth = 0u) {
        if (depth > 64u) return false;
        SkipWs();
        if (AtEnd()) return false;
        const char tag = m_src[m_pos];
        if (tag == 'T') {
            ++m_pos;
            bool isCollapsed = false;
            if (!AtEnd() && Peek() == 'C') {
                isCollapsed = true;
                ++m_pos;
            }
            if (!Consume('(')) return false;
            keel::usize activeTab = 0u;
            if (!ParseUsize(activeTab)) return false;
            if (!Consume(';')) return false;

            DockNode node{};
            node.kind = DockNodeKind::Tabs;
            node.collapsed = isCollapsed;
            while (true) {
                DockPanelId pid{};
                if (!ParsePanelId(pid)) return false;
                if (!RegisterPanel(pid.as_ref())) return false;
                node.panelIds.push_back(pid);
                SkipWs();
                if (!AtEnd() && Peek() == ',') {
                    ++m_pos;
                    continue;
                }
                break;
            }
            if (!Consume(')')) return false;
            if (node.panelIds.empty() || activeTab >= node.panelIds.size()) return false;
            node.activeTab = activeTab;
            outIdx = keel::as<keel::u32>(outNodes.size());
            outNodes.push_back(keel::move(node));
            return true;
        }
        if (tag == 'H' || tag == 'V') {
            ++m_pos;
            bool isCollapsed = false;
            if (!AtEnd() && Peek() == 'C') {
                isCollapsed = true;
                ++m_pos;
            }
            if (!Consume('(')) return false;
            keel::f32 ratio = 0.5f;
            if (!ParseFloat(ratio)) return false;
            if (!(ratio > 0.0f && ratio < 1.0f)) return false;
            if (!Consume(',')) return false;

            const keel::u32 splitIdx = keel::as<keel::u32>(outNodes.size());
            DockNode splitNode{};
            splitNode.kind = DockNodeKind::Split;
            splitNode.orientation = (tag == 'H') ? Orientation::Horizontal : Orientation::Vertical;
            splitNode.ratio = ClampRatio(ratio);
            splitNode.collapsed = isCollapsed;
            outNodes.push_back(keel::move(splitNode));

            keel::u32 firstIdx = kDockInvalidNode;
            keel::u32 secondIdx = kDockInvalidNode;
            if (!ParseTreeNode(outNodes, firstIdx, depth + 1u)) return false;
            if (!Consume(',')) return false;
            if (!ParseTreeNode(outNodes, secondIdx, depth + 1u)) return false;
            if (!Consume(')')) return false;

            outNodes[splitIdx].first = firstIdx;
            outNodes[splitIdx].second = secondIdx;
            outIdx = splitIdx;
            return true;
        }
        return false;
    }

    bool ParseFloatCard(keel::Array<DockFloatCard>& outFloating) {
        if (!Consume('F')) return false;
        if (!Consume('(')) return false;
        DockPanelId pid{};
        if (!ParsePanelId(pid)) return false;
        if (!RegisterPanel(pid.as_ref())) return false;
        if (!Consume(',')) return false;
        keel::f32 x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        if (!ParseFloat(x)) return false;
        if (!Consume(',')) return false;
        if (!ParseFloat(y)) return false;
        if (!Consume(',')) return false;
        if (!ParseFloat(w)) return false;
        if (!Consume(',')) return false;
        if (!ParseFloat(h)) return false;
        if (w <= 0.0f || h <= 0.0f) return false;
        bool minimized = false;
        SkipWs();
        if (!AtEnd() && Peek() == ',') {
            ++m_pos;
            keel::usize minFlag = 0u;
            if (!ParseUsize(minFlag) || minFlag > 1u) return false;
            minimized = (minFlag != 0u);
        }
        if (!Consume(')')) return false;

        DockFloatCard card{};
        card.panelId = pid;
        card.bounds = Rect(x, y, w, h);
        card.zOrder = keel::as<keel::u32>(outFloating.size() + 1u);
        card.minimized = minimized;
        outFloating.push_back(card);
        return true;
    }

    keel::StringRef m_src{};
    keel::usize m_pos{0u};
    keel::Array<DockPanelId> m_seenIds;
};

[[nodiscard]] DockPanelId FindFirstPanelInSubtree(
    keel::ArrayRef<DockNode> nodes,
    keel::u32 idx,
    keel::u32 depth = 0u
) noexcept {
    if (idx >= nodes.size() || depth > 64u) return {};
    const DockNode& n = nodes[idx];
    if (n.kind == DockNodeKind::Tabs) {
        return n.panelIds.empty() ? DockPanelId{} : n.panelIds[0];
    }
    DockPanelId p = FindFirstPanelInSubtree(nodes, n.first, depth + 1u);
    if (!p.empty()) return p;
    return FindFirstPanelInSubtree(nodes, n.second, depth + 1u);
}

} // namespace

bool DockLayout::IsValidPanelId(keel::StringRef id) noexcept {
    if (id.empty() || id.size() >= 64u) return false;
    if (IsAsciiWhitespace(id.front()) || IsAsciiWhitespace(id.back())) return false;
    for (keel::usize i = 0; i < id.size(); ++i) {
        const keel::u8 c = keel::as<keel::u8>(id[i]);
        if (c < 0x20u || c == '(' || c == ')' || c == ',' || c == ';') {
            return false;
        }
    }
    return true;
}

DockLayout DockLayout::Clone() const {
    DockLayout copy;
    copy.m_rootIndex = m_rootIndex;
    copy.m_revision = m_revision;
    copy.m_persistentRevision = m_persistentRevision;
    copy.m_nodes.reserve(m_nodes.size());
    for (const auto& n : m_nodes) {
        DockNode cn{};
        cn.kind = n.kind;
        cn.orientation = n.orientation;
        cn.ratio = n.ratio;
        cn.first = n.first;
        cn.second = n.second;
        cn.group = n.group;
        cn.activeTab = n.activeTab;
        cn.collapsed = n.collapsed;
        cn.placeholder = n.placeholder;
        cn.placeholderEdge = n.placeholderEdge;
        for (const auto& pid : n.panelIds) {
            cn.panelIds.push_back(pid);
        }
        copy.m_nodes.push_back(keel::move(cn));
    }
    copy.m_floating.reserve(m_floating.size());
    for (const auto& f : m_floating) {
        copy.m_floating.push_back(f);
    }
    copy.m_closedPanels.reserve(m_closedPanels.size());
    for (const auto& c : m_closedPanels) {
        copy.m_closedPanels.push_back(c);
    }
    copy.m_closedHistory.reserve(m_closedHistory.size());
    for (const auto& h : m_closedHistory) {
        copy.m_closedHistory.push_back(h);
    }
    copy.m_panelGroups.reserve(m_panelGroups.size());
    for (const auto& pg : m_panelGroups) {
        copy.m_panelGroups.push_back(pg);
    }
    copy.m_panelDefaults.reserve(m_panelDefaults.size());
    for (const auto& pd : m_panelDefaults) {
        copy.m_panelDefaults.push_back(pd);
    }
    for (const auto& ga : m_groupActivePanels) {
        copy.m_groupActivePanels.push_back(ga);
    }
    copy.m_lastActivePanelId = m_lastActivePanelId;
    copy.m_expandedPanelId = m_expandedPanelId;
    copy.m_expandedFullscreen = m_expandedFullscreen;
    return copy;
}

void DockLayout::Clear() noexcept {
    m_nodes.clear();
    m_rootIndex = kDockInvalidNode;
    m_floating.clear();
    m_closedPanels.clear();
    m_closedHistory.clear();
    m_panelGroups.clear();
    m_panelDefaults.clear();
    m_groupActivePanels.clear();
    m_lastActivePanelId.clear();
    m_expandedPanelId.clear();
    m_expandedFullscreen = false;
    BumpRevision(true);
}

bool DockLayout::IsEmpty() const noexcept {
    return m_rootIndex == kDockInvalidNode && m_floating.empty();
}

keel::u32 DockLayout::FindPanelNode(keel::StringRef id) const noexcept {
    if (id.empty()) return kDockInvalidNode;
    for (keel::usize i = 0; i < m_nodes.size(); ++i) {
        const DockNode& n = m_nodes[i];
        if (n.kind != DockNodeKind::Tabs) continue;
        for (const auto& pid : n.panelIds) {
            if (pid.as_ref() == id) {
                return keel::as<keel::u32>(i);
            }
        }
    }
    return kDockInvalidNode;
}

keel::u32 DockLayout::FindFirstTabNode() const noexcept {
    if (m_rootIndex >= m_nodes.size()) return kDockInvalidNode;
    const keel::u32 fromTree = FindFirstRealTabRec(m_nodes, m_rootIndex);
    if (fromTree != kDockInvalidNode) {
        return fromTree;
    }
    for (keel::usize i = 0; i < m_nodes.size(); ++i) {
        if (m_nodes[i].kind == DockNodeKind::Tabs &&
            !m_nodes[i].placeholder &&
            !m_nodes[i].panelIds.empty()) {
            return keel::as<keel::u32>(i);
        }
    }
    return kDockInvalidNode;
}

DockFloatCard* DockLayout::FindFloatCard(keel::StringRef id) noexcept {
    for (auto& f : m_floating) {
        if (f.panelId.as_ref() == id) return &f;
    }
    return nullptr;
}

const DockFloatCard* DockLayout::FindFloatCard(keel::StringRef id) const noexcept {
    for (const auto& f : m_floating) {
        if (f.panelId.as_ref() == id) return &f;
    }
    return nullptr;
}

bool DockLayout::HasDockedPanel(keel::StringRef id) const noexcept {
    return FindPanelNode(id) != kDockInvalidNode;
}

bool DockLayout::IsPanelFloating(keel::StringRef id) const noexcept {
    return FindFloatCard(id) != nullptr;
}

bool DockLayout::HasPanel(keel::StringRef id) const noexcept {
    return HasDockedPanel(id) || IsPanelFloating(id);
}

bool DockLayout::IsPanelClosed(keel::StringRef id) const noexcept {
    for (const auto& c : m_closedPanels) {
        if (c.as_ref() == id) return true;
    }
    return false;
}

bool DockLayout::IsPanelActive(keel::StringRef id) const noexcept {
    if (!id.empty() && m_expandedPanelId.as_ref() == id) {
        return true;
    }
    const keel::u32 nodeIdx = FindPanelNode(id);
    if (nodeIdx != kDockInvalidNode && nodeIdx < m_nodes.size()) {
        if (IsPanelCollapsed(id)) {
            return false;
        }
        const DockNode& n = m_nodes[nodeIdx];
        if (n.activeTab < n.panelIds.size() && n.panelIds[n.activeTab].as_ref() == id) {
            return true;
        }
        return false;
    }
    if (const DockFloatCard* f = FindFloatCard(id)) {
        return !f->minimized;
    }
    return false;
}

keel::u32 DockLayout::NextZOrder() const noexcept {
    keel::u32 maxZ = 0u;
    for (const auto& f : m_floating) {
        if (f.zOrder > maxZ) maxZ = f.zOrder;
    }
    return maxZ + 1u;
}

keel::u32 DockLayout::FindParentSplit(keel::u32 childIdx) const noexcept {
    for (keel::usize i = 0; i < m_nodes.size(); ++i) {
        const DockNode& n = m_nodes[i];
        if (n.kind == DockNodeKind::Split && (n.first == childIdx || n.second == childIdx)) {
            return keel::as<keel::u32>(i);
        }
    }
    return kDockInvalidNode;
}

void DockLayout::CompactNodes() {
    if (m_rootIndex >= m_nodes.size()) {
        m_nodes.clear();
        m_rootIndex = kDockInvalidNode;
        return;
    }

    keel::Array<DockNode> compacted;
    compacted.reserve(m_nodes.size());

    auto copyRec = [&](auto&& self, keel::u32 oldIdx, keel::u32 depth) -> keel::u32 {
        if (oldIdx >= m_nodes.size() || depth > 64u) return kDockInvalidNode;
        const keel::u32 newIdx = keel::as<keel::u32>(compacted.size());
        DockNode copy{};
        copy.kind = m_nodes[oldIdx].kind;
        copy.orientation = m_nodes[oldIdx].orientation;
        copy.ratio = ClampRatio(m_nodes[oldIdx].ratio);
        copy.group = m_nodes[oldIdx].group;
        copy.activeTab = m_nodes[oldIdx].activeTab;
        copy.collapsed = m_nodes[oldIdx].collapsed;
        copy.placeholder = m_nodes[oldIdx].placeholder;
        copy.placeholderEdge = m_nodes[oldIdx].placeholderEdge;
        for (const auto& pid : m_nodes[oldIdx].panelIds) {
            copy.panelIds.push_back(pid);
        }
        compacted.push_back(keel::move(copy));
        if (m_nodes[oldIdx].kind == DockNodeKind::Split) {
            const keel::u32 f = self(self, m_nodes[oldIdx].first, depth + 1u);
            const keel::u32 s = self(self, m_nodes[oldIdx].second, depth + 1u);
            compacted[newIdx].first = f;
            compacted[newIdx].second = s;
        }
        return newIdx;
    };

    const keel::u32 newRoot = copyRec(copyRec, m_rootIndex, 0u);
    m_nodes = keel::move(compacted);
    m_rootIndex = newRoot;
    if (m_rootIndex < m_nodes.size() && CountSubtreePanelsRec(m_nodes, m_rootIndex) == 0u) {
        m_nodes.clear();
        m_rootIndex = kDockInvalidNode;
        return;
    }
    EnsureAtLeastOneExpanded();
}

bool DockLayout::UncollapsePathToRoot(keel::u32 nodeIdx) noexcept {
    bool changed = false;
    keel::u32 cur = nodeIdx;
    keel::u32 depth = 0u;
    while (cur != kDockInvalidNode && cur < m_nodes.size() && depth < 64u) {
        if (m_nodes[cur].collapsed) {
            m_nodes[cur].collapsed = false;
            changed = true;
        }
        cur = FindParentSplit(cur);
        ++depth;
    }
    return changed;
}

void DockLayout::EnsureAtLeastOneExpanded() noexcept {
    if (m_rootIndex >= m_nodes.size()) {
        return;
    }
    if (HasExpandedTabOutside(m_nodes, m_rootIndex, kDockInvalidNode)) {
        return;
    }
    const keel::u32 firstTab = FindFirstTabNode();
    if (firstTab != kDockInvalidNode) {
        keel::discard(UncollapsePathToRoot(firstTab));
    }
}

void DockLayout::EraseClosedRecord(keel::StringRef id) {
    for (keel::usize i = 0; i < m_closedPanels.size(); ++i) {
        if (m_closedPanels[i].as_ref() == id) {
            m_closedPanels.remove_at(i);
            break;
        }
    }
    for (keel::usize i = 0; i < m_closedHistory.size(); ++i) {
        if (m_closedHistory[i].panelId.as_ref() == id) {
            m_closedHistory.remove_at(i);
            break;
        }
    }
}

void DockLayout::CaptureRestoreHint(
    keel::StringRef id,
    DockPanelId& outTarget,
    DockSide& outSide,
    keel::f32& outRatio
) const noexcept {
    outTarget.clear();
    outSide = DockSide::Center;
    outRatio = 0.5f;

    const keel::u32 tabIdx = FindPanelNode(id);
    if (tabIdx == kDockInvalidNode || tabIdx >= m_nodes.size()) return;
    const DockNode& tab = m_nodes[tabIdx];
    for (const auto& pid : tab.panelIds) {
        if (pid.as_ref() != id) {
            outTarget = pid;
            outSide = DockSide::Center;
            outRatio = 0.5f;
            return;
        }
    }
    const keel::u32 parentIdx = FindParentSplit(tabIdx);
    if (parentIdx != kDockInvalidNode && parentIdx < m_nodes.size()) {
        const DockNode& parent = m_nodes[parentIdx];
        const bool isFirst = (parent.first == tabIdx);
        const keel::u32 sibIdx = isFirst ? parent.second : parent.first;
        if (parent.orientation == Orientation::Horizontal) {
            outSide = isFirst ? DockSide::Left : DockSide::Right;
        } else {
            outSide = isFirst ? DockSide::Top : DockSide::Bottom;
        }
        outRatio = isFirst ? ClampRatio(parent.ratio) : ClampRatio(1.0f - parent.ratio);

        // When sibling is a split subtree and this panel sits on an outer perimeter edge of the entire root
        // (every ancestor split up to m_rootIndex shares parent.orientation and the same side),
        // leave outTarget empty so ReopenPanel/RedockPanel restores onto the root edge instead of
        // splitting an unrelated leaf inside the sibling subtree.
        bool isRootOuterEdge = false;
        if (sibIdx < m_nodes.size() && m_nodes[sibIdx].kind == DockNodeKind::Split) {
            isRootOuterEdge = true;
            keel::u32 cur = parentIdx;
            keel::u32 depth = 0u;
            while (cur != m_rootIndex && depth < 64u) {
                const keel::u32 ancIdx = FindParentSplit(cur);
                if (ancIdx == kDockInvalidNode || ancIdx >= m_nodes.size()) {
                    isRootOuterEdge = false;
                    break;
                }
                const DockNode& anc = m_nodes[ancIdx];
                const bool ancIsFirst = (anc.first == cur);
                if (anc.orientation != parent.orientation || ancIsFirst != isFirst) {
                    isRootOuterEdge = false;
                    break;
                }
                cur = ancIdx;
                ++depth;
            }
        }
        if (isRootOuterEdge) {
            outTarget.clear();
        } else {
            outTarget = FindFirstPanelInSubtree(m_nodes, sibIdx);
        }
    }
}

bool DockLayout::RemoveLeafNode(keel::u32 leafIdx) {
    if (leafIdx >= m_nodes.size() || m_nodes[leafIdx].kind != DockNodeKind::Tabs) {
        return false;
    }
    if (leafIdx == m_rootIndex) {
        m_nodes.clear();
        m_rootIndex = kDockInvalidNode;
        return true;
    }
    const keel::u32 parentIdx = FindParentSplit(leafIdx);
    if (parentIdx == kDockInvalidNode || parentIdx >= m_nodes.size()) {
        return false;
    }
    const keel::u32 sibIdx = (m_nodes[parentIdx].first == leafIdx)
        ? m_nodes[parentIdx].second
        : m_nodes[parentIdx].first;
    if (parentIdx == m_rootIndex) {
        m_rootIndex = sibIdx;
    } else {
        const keel::u32 grandIdx = FindParentSplit(parentIdx);
        if (grandIdx != kDockInvalidNode && grandIdx < m_nodes.size()) {
            if (m_nodes[grandIdx].first == parentIdx) {
                m_nodes[grandIdx].first = sibIdx;
            } else if (m_nodes[grandIdx].second == parentIdx) {
                m_nodes[grandIdx].second = sibIdx;
            }
        }
    }
    CompactNodes();
    return true;
}

bool DockLayout::RemoveFromDockedTree(keel::StringRef id) {
    const keel::u32 tabIdx = FindPanelNode(id);
    if (tabIdx == kDockInvalidNode || tabIdx >= m_nodes.size()) return false;

    DockNode& tab = m_nodes[tabIdx];
    keel::usize foundIdx = keel::kInvalidIndex;
    for (keel::usize i = 0; i < tab.panelIds.size(); ++i) {
        if (tab.panelIds[i].as_ref() == id) {
            foundIdx = i;
            break;
        }
    }
    if (foundIdx == keel::kInvalidIndex) return false;

    tab.panelIds.remove_at(foundIdx);
    if (!tab.panelIds.empty()) {
        if (tab.activeTab >= tab.panelIds.size()) {
            tab.activeTab = tab.panelIds.size() - 1u;
        } else if (foundIdx < tab.activeTab) {
            --tab.activeTab;
        }
        BumpRevision(true);
        return true;
    }

    // Tab group is now empty: collapse its parent split node and promote sibling
    keel::discard(RemoveLeafNode(tabIdx));
    BumpRevision(true);
    return true;
}

bool DockLayout::RemoveFromFloating(keel::StringRef id) {
    for (keel::usize i = 0; i < m_floating.size(); ++i) {
        if (m_floating[i].panelId.as_ref() == id) {
            m_floating.remove_at(i);
            BumpRevision(true);
            return true;
        }
    }
    return false;
}

void DockLayout::RefreshActiveRecordsAfterRemoval(
    keel::StringRef removedId,
    keel::StringRef priorGroup,
    keel::StringRef preferredPanelId
) noexcept {
    auto isPreferredInGroup = [&](keel::StringRef pid, keel::StringRef grp) noexcept -> bool {
        if (pid.empty() || IsPanelClosed(pid)) return false;
        if (PanelGroup(pid) == grp) return true;
        const keel::u32 nIdx = FindPanelNode(pid);
        return (nIdx != kDockInvalidNode && nIdx < m_nodes.size() && m_nodes[nIdx].group.as_ref() == grp);
    };

    bool erasedGroupRec = false;
    for (keel::usize i = 0u; i < m_groupActivePanels.size(); ++i) {
        if (m_groupActivePanels[i].activePanelId.as_ref() == removedId) {
            m_groupActivePanels.remove_at(i);
            erasedGroupRec = true;
            break;
        }
    }
    if (erasedGroupRec && !priorGroup.empty()) {
        const keel::StringRef fallback = isPreferredInGroup(preferredPanelId, priorGroup)
            ? preferredPanelId
            : ActivePanelInGroup(priorGroup);
        if (!fallback.empty()) {
            m_groupActivePanels.push_back(GroupActiveRecord{DockGroupId(priorGroup), DockPanelId(fallback)});
        }
    }
    if (m_lastActivePanelId.as_ref() == removedId) {
        m_lastActivePanelId.clear();
        if (!preferredPanelId.empty() && !IsPanelClosed(preferredPanelId)) {
            m_lastActivePanelId = DockPanelId(preferredPanelId);
        } else if (!priorGroup.empty()) {
            const keel::StringRef fallback = ActivePanelInGroup(priorGroup);
            if (!fallback.empty()) {
                m_lastActivePanelId = DockPanelId(fallback);
            }
        }
    }
}

bool DockLayout::RemovePanel(keel::StringRef id) {
    if (id.empty()) return false;
    const DockGroupId priorGroup(PanelGroup(id));
    DockPanelId siblingAnchor{};
    const keel::u32 priorNode = FindPanelNode(id);
    if (priorNode != kDockInvalidNode && priorNode < m_nodes.size()) {
        for (const auto& pid : m_nodes[priorNode].panelIds) {
            if (pid.as_ref() != id) {
                siblingAnchor = pid;
                break;
            }
        }
    }
    if (m_expandedPanelId.as_ref() == id) {
        m_expandedPanelId.clear();
        m_expandedFullscreen = false;
    }
    const bool r1 = RemoveFromDockedTree(id);
    const bool r2 = RemoveFromFloating(id);
    for (keel::usize i = 0u; i < m_panelGroups.size(); ++i) {
        if (m_panelGroups[i].panelId.as_ref() == id) {
            m_panelGroups.remove_at(i);
            break;
        }
    }
    DockPanelId preferredPanel{};
    if (!siblingAnchor.empty()) {
        const keel::u32 sibNode = FindPanelNode(siblingAnchor.as_ref());
        if (sibNode != kDockInvalidNode && sibNode < m_nodes.size() && !m_nodes[sibNode].panelIds.empty()) {
            const keel::usize ai = (m_nodes[sibNode].activeTab < m_nodes[sibNode].panelIds.size())
                ? m_nodes[sibNode].activeTab
                : 0u;
            preferredPanel = m_nodes[sibNode].panelIds[ai];
        }
    }
    RefreshActiveRecordsAfterRemoval(id, priorGroup.as_ref(), preferredPanel.as_ref());
    return r1 || r2;
}

bool DockLayout::ClosePanel(keel::StringRef id) {
    if (!IsValidPanelId(id)) return false;
    const DockGroupId priorGroup(PanelGroup(id));
    DockPanelId siblingAnchor{};
    const keel::u32 priorNode = FindPanelNode(id);
    if (priorNode != kDockInvalidNode && priorNode < m_nodes.size()) {
        for (const auto& pid : m_nodes[priorNode].panelIds) {
            if (pid.as_ref() != id) {
                siblingAnchor = pid;
                break;
            }
        }
    }

    ClosedPanelRecord rec{};
    rec.panelId = DockPanelId(id);
    if (const DockFloatCard* f = FindFloatCard(id)) {
        rec.lastDockTarget = f->lastDockTarget;
        rec.lastDockSide = f->lastDockSide;
        rec.lastDockRatio = f->lastDockRatio;
    } else {
        CaptureRestoreHint(id, rec.lastDockTarget, rec.lastDockSide, rec.lastDockRatio);
    }

    if (m_expandedPanelId.as_ref() == id) {
        m_expandedPanelId.clear();
        m_expandedFullscreen = false;
    }
    const bool r1 = RemoveFromDockedTree(id);
    const bool r2 = RemoveFromFloating(id);
    const bool removed = r1 || r2;
    DockPanelId preferredPanel{};
    if (!siblingAnchor.empty()) {
        const keel::u32 sibNode = FindPanelNode(siblingAnchor.as_ref());
        if (sibNode != kDockInvalidNode && sibNode < m_nodes.size() && !m_nodes[sibNode].panelIds.empty()) {
            const keel::usize ai = (m_nodes[sibNode].activeTab < m_nodes[sibNode].panelIds.size())
                ? m_nodes[sibNode].activeTab
                : 0u;
            preferredPanel = m_nodes[sibNode].panelIds[ai];
        }
    }
    RefreshActiveRecordsAfterRemoval(id, priorGroup.as_ref(), preferredPanel.as_ref());
    if (!IsPanelClosed(id)) {
        m_closedPanels.push_back(DockPanelId(id));
        if (removed) {
            m_closedHistory.push_back(rec);
        }
        BumpRevision(true);
    }
    return removed;
}

const DockLayout::PanelDefaultDockRecord* DockLayout::FindPanelDefaultDock(keel::StringRef id) const noexcept {
    if (id.empty()) return nullptr;
    for (const auto& rec : m_panelDefaults) {
        if (rec.panelId.as_ref() == id) {
            return &rec;
        }
    }
    return nullptr;
}

void DockLayout::SetPanelDefaultDock(
    keel::StringRef panelId,
    DockSide side,
    keel::StringRef targetPanelId,
    keel::f32 ratio,
    keel::StringRef targetGroup
) {
    if (!IsValidPanelId(panelId)) return;
    const DockPanelId targetId = IsValidPanelId(targetPanelId) ? DockPanelId(targetPanelId) : DockPanelId{};
    const DockGroupId grpId = targetGroup.empty() ? DockGroupId{} : MakeDockGroupId(targetGroup);
    const keel::f32 clampedRatio = ClampRatio(ratio);

    for (keel::usize i = 0u; i < m_panelDefaults.size(); ++i) {
        if (m_panelDefaults[i].panelId.as_ref() == panelId) {
            m_panelDefaults[i].side = side;
            m_panelDefaults[i].targetPanelId = targetId;
            m_panelDefaults[i].targetGroup = grpId;
            m_panelDefaults[i].ratio = clampedRatio;
            return;
        }
    }
    m_panelDefaults.push_back(PanelDefaultDockRecord{
        .panelId = DockPanelId(panelId),
        .side = side,
        .targetPanelId = targetId,
        .targetGroup = grpId,
        .ratio = clampedRatio
    });
}

bool DockLayout::DockWithHintOrDefault(
    keel::StringRef id,
    bool hasHint,
    keel::StringRef hintTarget,
    DockSide hintSide,
    keel::f32 hintRatio
) {
    if (hasHint) {
        if (!hintTarget.empty()) {
            if (HasDockedPanel(hintTarget)) {
                return DockPanel(id, hintSide, hintTarget, hintRatio);
            }
            // Recorded target panel no longer exists: prefer registered default dock
            // (which can target a live group or alternate root edge) before falling back to hintSide on root.
        } else if (hintSide != DockSide::Center) {
            return DockPanelToRoot(id, hintSide, hintRatio);
        }
    }

    const PanelDefaultDockRecord* def = FindPanelDefaultDock(id);
    const keel::StringRef grp = PanelGroup(id);
    if (!grp.empty()) {
        const DockSide fbSide = (def != nullptr) ? def->side : (hasHint ? hintSide : DockSide::Center);
        const keel::StringRef fbTarget = (def != nullptr) ? def->targetPanelId.as_ref() : keel::StringRef{};
        const keel::f32 fbRatio = (def != nullptr) ? def->ratio : (hasHint ? hintRatio : 0.5f);
        return DockPanelInGroup(id, grp, fbSide, fbTarget, fbRatio);
    }

    if (def != nullptr) {
        if (!def->targetPanelId.empty() && HasDockedPanel(def->targetPanelId.as_ref())) {
            return DockPanel(id, def->side, def->targetPanelId.as_ref(), def->ratio);
        }
        if (!def->targetGroup.empty()) {
            if (def->side != DockSide::Center) {
                const keel::u32 slotIdx = FindEmptyEdgeSlot(def->side);
                if (slotIdx != kDockInvalidNode) {
                    return MovePanelToNode(id, slotIdx, DockSide::Center, def->ratio);
                }
                const keel::u32 grpSubtree = FindGroupSubtree(def->targetGroup.as_ref());
                if (grpSubtree != kDockInvalidNode && grpSubtree < m_nodes.size()) {
                    return MovePanelToNode(id, grpSubtree, def->side, def->ratio);
                }
            } else {
                const keel::u32 grpNode = FindActiveGroupNode(def->targetGroup.as_ref());
                if (grpNode != kDockInvalidNode && grpNode < m_nodes.size()) {
                    return MovePanelToNode(id, grpNode, def->side, def->ratio);
                }
            }
        }
        if (def->side != DockSide::Center) {
            return DockPanelToRoot(id, def->side, def->ratio);
        }
    }

    if (hasHint && hintSide != DockSide::Center) {
        return DockPanelToRoot(id, hintSide, hintRatio);
    }

    return DockPanel(id, DockSide::Center, {}, 0.5f);
}

bool DockLayout::ReopenPanel(keel::StringRef id) {
    if (!IsValidPanelId(id)) return false;
    if (HasPanel(id)) {
        EraseClosedRecord(id);
        return SetActivePanel(id);
    }

    bool hasHint = false;
    DockPanelId target{};
    DockSide side = DockSide::Center;
    keel::f32 ratio = 0.5f;
    for (const auto& h : m_closedHistory) {
        if (h.panelId.as_ref() == id) {
            hasHint = true;
            target = h.lastDockTarget;
            side = h.lastDockSide;
            ratio = h.lastDockRatio;
            break;
        }
    }
    EraseClosedRecord(id);
    return DockWithHintOrDefault(id, hasHint, target.as_ref(), side, ratio);
}

void DockLayout::SetPanelGroup(keel::StringRef panelId, keel::StringRef group) {
    if (!IsValidPanelId(panelId)) return;
    const DockGroupId clampedGroup = MakeDockGroupId(group);

    bool found = false;
    for (keel::usize i = 0u; i < m_panelGroups.size(); ++i) {
        if (m_panelGroups[i].panelId.as_ref() == panelId) {
            if (clampedGroup.empty()) {
                m_panelGroups.remove_at(i);
            } else {
                m_panelGroups[i].group = clampedGroup;
            }
            found = true;
            break;
        }
    }
    if (!found && !clampedGroup.empty()) {
        m_panelGroups.push_back(PanelGroupRecord{DockPanelId(panelId), clampedGroup});
    }

    const keel::u32 nodeIdx = FindPanelNode(panelId);
    if (nodeIdx != kDockInvalidNode && nodeIdx < m_nodes.size()) {
        DockNode& tab = m_nodes[nodeIdx];
        if (!clampedGroup.empty() && (tab.group.empty() || tab.panelIds.size() == 1u)) {
            tab.group = clampedGroup;
        }
    }
}

keel::StringRef DockLayout::PanelGroup(keel::StringRef panelId) const noexcept {
    if (panelId.empty()) return {};
    for (const auto& pg : m_panelGroups) {
        if (pg.panelId.as_ref() == panelId) {
            return pg.group.as_ref();
        }
    }
    return {};
}

bool DockLayout::RecordGroupActivity(keel::StringRef panelId) {
    if (!IsValidPanelId(panelId)) return false;
    bool changed = false;
    if (m_lastActivePanelId.as_ref() != panelId) {
        m_lastActivePanelId = DockPanelId(panelId);
        changed = true;
    }
    keel::StringRef grp = PanelGroup(panelId);
    if (grp.empty()) {
        const keel::u32 nIdx = FindPanelNode(panelId);
        if (nIdx != kDockInvalidNode && nIdx < m_nodes.size()) {
            grp = m_nodes[nIdx].group.as_ref();
        }
    }
    if (grp.empty()) return changed;
    for (auto& rec : m_groupActivePanels) {
        if (rec.group.as_ref() == grp) {
            if (rec.activePanelId.as_ref() != panelId) {
                rec.activePanelId = DockPanelId(panelId);
                changed = true;
            }
            return changed;
        }
    }
    m_groupActivePanels.push_back(GroupActiveRecord{DockGroupId(grp), DockPanelId(panelId)});
    return true;
}

keel::StringRef DockLayout::ActivePanelId() const noexcept {
    if (!m_expandedPanelId.empty() &&
        HasPanel(m_expandedPanelId.as_ref()) &&
        !IsPanelClosed(m_expandedPanelId.as_ref())) {
        return m_expandedPanelId.as_ref();
    }
    if (!m_lastActivePanelId.empty() &&
        HasPanel(m_lastActivePanelId.as_ref()) &&
        !IsPanelClosed(m_lastActivePanelId.as_ref())) {
        return m_lastActivePanelId.as_ref();
    }
    return {};
}

keel::StringRef DockLayout::ActivePanelInGroup(keel::StringRef group) const noexcept {
    if (group.empty()) return {};
    for (const auto& rec : m_groupActivePanels) {
        if (rec.group.as_ref() == group && !rec.activePanelId.empty() && !IsPanelClosed(rec.activePanelId.as_ref())) {
            const keel::u32 nIdx = FindPanelNode(rec.activePanelId.as_ref());
            if (nIdx != kDockInvalidNode && nIdx < m_nodes.size()) {
                const DockNode& n = m_nodes[nIdx];
                if (!n.panelIds.empty()) {
                    const keel::usize ai = (n.activeTab < n.panelIds.size()) ? n.activeTab : 0u;
                    return n.panelIds[ai].as_ref();
                }
            } else if (IsPanelFloating(rec.activePanelId.as_ref())) {
                return rec.activePanelId.as_ref();
            }
        }
    }
    for (keel::usize i = 0u; i < m_nodes.size(); ++i) {
        const DockNode& n = m_nodes[i];
        if (n.kind == DockNodeKind::Tabs && !n.placeholder && !n.panelIds.empty()) {
            if (n.group.as_ref() == group || PanelGroup(n.panelIds[0].as_ref()) == group) {
                const keel::usize ai = (n.activeTab < n.panelIds.size()) ? n.activeTab : 0u;
                return n.panelIds[ai].as_ref();
            }
        }
    }
    for (const auto& f : m_floating) {
        if (PanelGroup(f.panelId.as_ref()) == group) {
            return f.panelId.as_ref();
        }
    }
    return {};
}

keel::u32 DockLayout::FindActiveGroupNode(keel::StringRef group) const noexcept {
    if (group.empty()) return kDockInvalidNode;
    for (const auto& rec : m_groupActivePanels) {
        if (rec.group.as_ref() == group && !rec.activePanelId.empty()) {
            const keel::u32 nodeIdx = FindPanelNode(rec.activePanelId.as_ref());
            if (nodeIdx != kDockInvalidNode && nodeIdx < m_nodes.size() &&
                m_nodes[nodeIdx].kind == DockNodeKind::Tabs &&
                (m_nodes[nodeIdx].group.empty() || m_nodes[nodeIdx].group.as_ref() == group)) {
                return nodeIdx;
            }
        }
    }
    for (keel::usize i = 0u; i < m_nodes.size(); ++i) {
        const DockNode& n = m_nodes[i];
        if (n.kind == DockNodeKind::Tabs && n.group.as_ref() == group) {
            return keel::as<keel::u32>(i);
        }
    }
    return kDockInvalidNode;
}

bool DockLayout::DockPanelInGroup(
    keel::StringRef id,
    keel::StringRef group,
    DockSide fallbackSide,
    keel::StringRef fallbackTarget,
    keel::f32 fallbackRatio
) {
    if (!IsValidPanelId(id)) return false;
    const DockGroupId clampedGroup = MakeDockGroupId(group);
    if (!clampedGroup.empty()) {
        SetPanelGroup(id, clampedGroup.as_ref());
        const keel::u32 grpNode = FindActiveGroupNode(clampedGroup.as_ref());
        if (grpNode != kDockInvalidNode && grpNode < m_nodes.size()) {
            const bool ok = MovePanelToNode(id, grpNode, DockSide::Center, 0.5f);
            if (ok) {
                const keel::u32 nIdx = FindPanelNode(id);
                if (nIdx != kDockInvalidNode && nIdx < m_nodes.size()) {
                    m_nodes[nIdx].group = clampedGroup;
                }
                RecordGroupActivity(id);
            }
            return ok;
        }
    }

    // Never merge a typed group panel as a tab into an unrelated/untyped pane when the tree already has nodes.
    DockSide resolvedSide = fallbackSide;
    if (!clampedGroup.empty() && resolvedSide == DockSide::Center && m_rootIndex < m_nodes.size()) {
        resolvedSide = DockSide::Right;
    }

    const bool ok = DockPanel(id, resolvedSide, fallbackTarget, fallbackRatio);
    if (ok && !clampedGroup.empty()) {
        const keel::u32 nIdx = FindPanelNode(id);
        if (nIdx != kDockInvalidNode && nIdx < m_nodes.size() &&
            (m_nodes[nIdx].group.empty() || m_nodes[nIdx].panelIds.size() == 1u)) {
            m_nodes[nIdx].group = clampedGroup;
        }
        RecordGroupActivity(id);
    }
    return ok;
}

bool DockLayout::DockPanelToRoot(keel::StringRef id, DockSide side, keel::f32 ratio) {
    if (!IsValidPanelId(id)) return false;
    EraseClosedRecord(id);

    // Avoid splitting sole real docked panel onto itself
    if (m_rootIndex < m_nodes.size() &&
        CountSubtreePanelsRec(m_nodes, m_rootIndex) == 1u &&
        HasDockedPanel(id)) {
        return false;
    }

    // If a transient empty edge slot is currently open on `side`, occupy it in place
    if (side != DockSide::Center) {
        const keel::u32 slotIdx = FindEmptyEdgeSlot(side);
        if (slotIdx != kDockInvalidNode) {
            return MovePanelToNode(id, slotIdx, DockSide::Center, ratio);
        }
    }

    RemoveFromDockedTree(id);
    RemoveFromFloating(id);

    if (m_rootIndex >= m_nodes.size()) {
        DockNode root{};
        root.kind = DockNodeKind::Tabs;
        root.group = DockGroupId(PanelGroup(id));
        root.panelIds.push_back(DockPanelId(id));
        root.activeTab = 0u;
        m_nodes.clear();
        m_nodes.push_back(keel::move(root));
        m_rootIndex = 0u;
        RecordGroupActivity(id);
        BumpRevision(true);
        return true;
    }

    if (side == DockSide::Center) {
        const keel::u32 firstTab = FindFirstTabNode();
        if (firstTab != kDockInvalidNode && firstTab < m_nodes.size()) {
            m_nodes[firstTab].panelIds.push_back(DockPanelId(id));
            m_nodes[firstTab].activeTab = m_nodes[firstTab].panelIds.size() - 1u;
            keel::discard(UncollapsePathToRoot(firstTab));
            RecordGroupActivity(id);
            BumpRevision(true);
            return true;
        }
        return false;
    }

    const keel::u32 oldRoot = m_rootIndex;
    const keel::u32 newTabIdx = keel::as<keel::u32>(m_nodes.size());
    DockNode newTab{};
    newTab.kind = DockNodeKind::Tabs;
    newTab.group = DockGroupId(PanelGroup(id));
    newTab.panelIds.push_back(DockPanelId(id));
    newTab.activeTab = 0u;
    m_nodes.push_back(keel::move(newTab));
    RecordGroupActivity(id);

    const bool isHoriz = (side == DockSide::Left || side == DockSide::Right);
    const bool isFirst = (side == DockSide::Left || side == DockSide::Top);
    const keel::f32 clamped = ClampRatio(ratio);

    const keel::u32 splitIdx = keel::as<keel::u32>(m_nodes.size());
    DockNode split{};
    split.kind = DockNodeKind::Split;
    split.orientation = isHoriz ? Orientation::Horizontal : Orientation::Vertical;
    split.first = isFirst ? newTabIdx : oldRoot;
    split.second = isFirst ? oldRoot : newTabIdx;
    split.ratio = isFirst ? clamped : ClampRatio(1.0f - clamped);
    m_nodes.push_back(keel::move(split));
    m_rootIndex = splitIdx;
    BumpRevision(true);
    return true;
}

bool DockLayout::MovePanelToNode(
    keel::StringRef id,
    keel::u32 targetNodeIdx,
    DockSide side,
    keel::f32 ratio,
    keel::usize insertIndex
) {
    if (!IsValidPanelId(id)) return false;
    EraseClosedRecord(id);

    if (targetNodeIdx >= m_nodes.size()) {
        return DockPanelToRoot(id, side, ratio);
    }

    const DockNode& tgtBefore = m_nodes[targetNodeIdx];
    const bool targetIsSplit = (tgtBefore.kind == DockNodeKind::Split);
    if (targetIsSplit && side == DockSide::Center) {
        return DockPanelToRoot(id, side, ratio);
    }

    // Check if dropping a sole tab onto its own group (no-op)
    const bool targetIsPlaceholder = !targetIsSplit && tgtBefore.placeholder;
    const DockSide placeholderEdge = tgtBefore.placeholderEdge;
    if (!targetIsSplit && !targetIsPlaceholder &&
        tgtBefore.panelIds.size() == 1u && tgtBefore.panelIds[0].as_ref() == id) {
        return false;
    }

    // Remember stable anchor panel(s) inside targetNodeIdx before removing `id` (compaction may re-index)
    DockPanelId anchorId{};
    keel::SmallArray<DockPanelId, 16> subtreeAnchors;
    if (targetIsSplit) {
        CollectSubtreePanelsExceptRec(m_nodes, targetNodeIdx, id, subtreeAnchors);
        if (subtreeAnchors.empty()) {
            return false;
        }
    } else if (!targetIsPlaceholder) {
        for (const auto& pid : tgtBefore.panelIds) {
            if (pid.as_ref() != id) {
                anchorId = pid;
                break;
            }
        }
    }

    RemoveFromDockedTree(id);
    RemoveFromFloating(id);

    if (targetIsPlaceholder) {
        const keel::u32 slotIdx = FindEmptyEdgeSlot(placeholderEdge);
        if (slotIdx != kDockInvalidNode && slotIdx < m_nodes.size()) {
            DockNode& dst = m_nodes[slotIdx];
            dst.placeholder = false;
            dst.placeholderEdge = DockSide::Center;
            dst.collapsed = false;
            dst.group = MakeDockGroupId(PanelGroup(id));
            dst.panelIds.clear();
            dst.panelIds.push_back(DockPanelId(id));
            dst.activeTab = 0u;
            keel::discard(UncollapsePathToRoot(slotIdx));
            RecordGroupActivity(id);
            BumpRevision(true);
            return true;
        }
        return DockPanelToRoot(id, side, ratio);
    }

    keel::u32 resolvedTarget = kDockInvalidNode;
    if (targetIsSplit) {
        for (keel::usize i = 0u; i < subtreeAnchors.size(); ++i) {
            const keel::u32 nIdx = FindPanelNode(subtreeAnchors[i].as_ref());
            if (nIdx == kDockInvalidNode) continue;
            resolvedTarget = (resolvedTarget == kDockInvalidNode)
                ? nIdx
                : FindCommonAncestor(resolvedTarget, nIdx);
        }
    } else {
        resolvedTarget = anchorId.empty() ? FindFirstTabNode() : FindPanelNode(anchorId.as_ref());
    }
    if (resolvedTarget == kDockInvalidNode || resolvedTarget >= m_nodes.size()) {
        return DockPanelToRoot(id, side, ratio);
    }

    if (side == DockSide::Center) {
        DockNode& dst = m_nodes[resolvedTarget];
        const keel::usize pos = (insertIndex < dst.panelIds.size()) ? insertIndex : dst.panelIds.size();
        dst.panelIds.push_back(DockPanelId(id));
        for (keel::usize i = dst.panelIds.size() - 1u; i > pos; --i) {
            dst.panelIds[i] = dst.panelIds[i - 1u];
        }
        dst.panelIds[pos] = DockPanelId(id);
        dst.activeTab = pos;
        keel::discard(UncollapsePathToRoot(resolvedTarget));
        if (dst.group.empty() && dst.panelIds.size() == 1u) {
            dst.group = MakeDockGroupId(PanelGroup(id));
        }
        RecordGroupActivity(id);
        BumpRevision(true);
        return true;
    }

    const keel::u32 parentIdx = FindParentSplit(resolvedTarget);
    const keel::u32 newTabIdx = keel::as<keel::u32>(m_nodes.size());
    DockNode newTab{};
    newTab.kind = DockNodeKind::Tabs;
    newTab.group = DockGroupId(PanelGroup(id));
    newTab.panelIds.push_back(DockPanelId(id));
    newTab.activeTab = 0u;
    m_nodes.push_back(keel::move(newTab));
    RecordGroupActivity(id);

    const bool isHoriz = (side == DockSide::Left || side == DockSide::Right);
    const bool isFirst = (side == DockSide::Left || side == DockSide::Top);
    const keel::f32 clamped = ClampRatio(ratio);

    const keel::u32 splitIdx = keel::as<keel::u32>(m_nodes.size());
    DockNode split{};
    split.kind = DockNodeKind::Split;
    split.orientation = isHoriz ? Orientation::Horizontal : Orientation::Vertical;
    split.first = isFirst ? newTabIdx : resolvedTarget;
    split.second = isFirst ? resolvedTarget : newTabIdx;
    split.ratio = isFirst ? clamped : ClampRatio(1.0f - clamped);
    m_nodes.push_back(keel::move(split));

    if (parentIdx == kDockInvalidNode) {
        m_rootIndex = splitIdx;
    } else if (m_nodes[parentIdx].first == resolvedTarget) {
        m_nodes[parentIdx].first = splitIdx;
    } else {
        m_nodes[parentIdx].second = splitIdx;
    }
    keel::discard(UncollapsePathToRoot(newTabIdx));
    BumpRevision(true);
    return true;
}

bool DockLayout::DockPanel(
    keel::StringRef id,
    DockSide side,
    keel::StringRef targetPanelId,
    keel::f32 ratio
) {
    if (!IsValidPanelId(id)) return false;
    EraseClosedRecord(id);

    if (targetPanelId.empty()) {
        return DockPanelToRoot(id, side, ratio);
    }
    if (targetPanelId == id) {
        return SetActivePanel(id);
    }
    const keel::u32 targetNode = FindPanelNode(targetPanelId);
    if (targetNode == kDockInvalidNode) {
        return DockPanelToRoot(id, side, ratio);
    }
    return MovePanelToNode(id, targetNode, side, ratio);
}

bool DockLayout::ReorderTab(keel::u32 tabNodeIdx, keel::usize fromIndex, keel::usize toIndex) {
    if (tabNodeIdx >= m_nodes.size() || m_nodes[tabNodeIdx].kind != DockNodeKind::Tabs) {
        return false;
    }
    DockNode& tab = m_nodes[tabNodeIdx];
    const keel::usize n = tab.panelIds.size();
    if (n <= 1u || fromIndex >= n) return false;
    if (toIndex >= n) toIndex = n - 1u;
    if (fromIndex == toIndex) return false;

    const DockPanelId activeId = (tab.activeTab < n) ? tab.panelIds[tab.activeTab] : DockPanelId{};
    const DockPanelId moved = tab.panelIds[fromIndex];
    tab.panelIds.remove_at(fromIndex);
    tab.panelIds.push_back(moved);
    for (keel::usize i = tab.panelIds.size() - 1u; i > toIndex; --i) {
        tab.panelIds[i] = tab.panelIds[i - 1u];
    }
    tab.panelIds[toIndex] = moved;

    for (keel::usize i = 0; i < tab.panelIds.size(); ++i) {
        if (tab.panelIds[i] == activeId) {
            tab.activeTab = i;
            break;
        }
    }
    BumpRevision(true);
    return true;
}

bool DockLayout::FloatPanel(keel::StringRef id, Rect localBounds) {
    if (!IsValidPanelId(id)) return false;
    EraseClosedRecord(id);

    if (DockFloatCard* existing = FindFloatCard(id)) {
        existing->bounds = localBounds;
        existing->zOrder = NextZOrder();
        existing->minimized = false;
        RecordGroupActivity(id);
        BumpRevision(true);
        return true;
    }

    DockPanelId hintTarget{};
    DockSide hintSide = DockSide::Center;
    keel::f32 hintRatio = 0.5f;
    CaptureRestoreHint(id, hintTarget, hintSide, hintRatio);

    RemoveFromDockedTree(id);

    DockFloatCard card{};
    card.panelId = DockPanelId(id);
    card.bounds = Rect(
        localBounds.x,
        localBounds.y,
        keel::max(kFloatMinWidthDp, localBounds.w),
        keel::max(kFloatMinHeightDp, localBounds.h)
    );
    card.zOrder = NextZOrder();
    card.minimized = false;
    card.lastDockTarget = hintTarget;
    card.lastDockSide = hintSide;
    card.lastDockRatio = hintRatio;
    m_floating.push_back(card);
    RecordGroupActivity(id);
    BumpRevision(true);
    return true;
}

bool DockLayout::RedockPanel(keel::StringRef id) {
    DockFloatCard* card = FindFloatCard(id);
    if (!card) return false;

    const DockPanelId target = card->lastDockTarget;
    const DockSide side = card->lastDockSide;
    const keel::f32 ratio = card->lastDockRatio;
    const bool hasHint = !target.empty() || side != DockSide::Center;

    RemoveFromFloating(id);
    return DockWithHintOrDefault(id, hasHint, target.as_ref(), side, ratio);
}

bool DockLayout::SetActivePanel(keel::StringRef id) {
    const keel::u32 nodeIdx = FindPanelNode(id);
    if (nodeIdx != kDockInvalidNode && nodeIdx < m_nodes.size()) {
        DockNode& tab = m_nodes[nodeIdx];
        for (keel::usize i = 0; i < tab.panelIds.size(); ++i) {
            if (tab.panelIds[i].as_ref() == id) {
                const bool uncollapsed = UncollapsePathToRoot(nodeIdx);
                const bool tabChanged = (tab.activeTab != i);
                tab.activeTab = i;
                const bool activeChanged = RecordGroupActivity(id);
                if (tabChanged || uncollapsed) {
                    BumpRevision(true);
                } else if (activeChanged) {
                    BumpRevision(false);
                }
                return true;
            }
        }
    }
    if (BringFloatToFront(id)) {
        if (RecordGroupActivity(id)) {
            BumpRevision(false);
        }
        return true;
    }
    return false;
}

bool DockLayout::IsNodeCollapsed(keel::u32 nodeIdx) const noexcept {
    if (nodeIdx >= m_nodes.size()) {
        return false;
    }
    return m_nodes[nodeIdx].collapsed;
}

bool DockLayout::IsSubtreeCollapsed(keel::u32 nodeIdx) const noexcept {
    if (nodeIdx >= m_nodes.size()) {
        return false;
    }
    return IsSubtreeCollapsedRec(m_nodes, nodeIdx);
}

bool DockLayout::CanCollapseNode(keel::u32 nodeIdx) const noexcept {
    if (nodeIdx >= m_nodes.size() || m_rootIndex >= m_nodes.size()) {
        return false;
    }
    return HasExpandedTabOutside(m_nodes, m_rootIndex, nodeIdx);
}

bool DockLayout::SetNodeCollapsed(keel::u32 nodeIdx, bool collapsed) noexcept {
    if (nodeIdx >= m_nodes.size() || m_nodes[nodeIdx].placeholder) {
        return false;
    }
    if (collapsed) {
        if (!CanCollapseNode(nodeIdx)) {
            return false;
        }
        if (!m_nodes[nodeIdx].collapsed) {
            m_nodes[nodeIdx].collapsed = true;
            BumpRevision(true);
            return true;
        }
        return false;
    }
    bool changed = UncollapsePathToRoot(nodeIdx);
    if (m_nodes[nodeIdx].kind == DockNodeKind::Split && IsSubtreeCollapsedRec(m_nodes, nodeIdx)) {
        changed = ClearSubtreeCollapsedRec(m_nodes, nodeIdx) || changed;
    }
    if (changed) {
        BumpRevision(true);
    }
    return changed;
}

bool DockLayout::ToggleNodeCollapsed(keel::u32 nodeIdx) noexcept {
    if (nodeIdx >= m_nodes.size()) {
        return false;
    }
    return SetNodeCollapsed(nodeIdx, !IsSubtreeCollapsed(nodeIdx));
}

bool DockLayout::IsPanelCollapsed(keel::StringRef id) const noexcept {
    keel::u32 cur = FindPanelNode(id);
    keel::u32 depth = 0u;
    while (cur != kDockInvalidNode && cur < m_nodes.size() && depth < 64u) {
        if (m_nodes[cur].collapsed) {
            return true;
        }
        cur = FindParentSplit(cur);
        ++depth;
    }
    return false;
}

bool DockLayout::SetPanelCollapsed(keel::StringRef id, bool collapsed) noexcept {
    return SetNodeCollapsed(FindPanelNode(id), collapsed);
}

bool DockLayout::ExpandAllCollapsed() noexcept {
    bool changed = false;
    for (auto& n : m_nodes) {
        if (n.collapsed) {
            n.collapsed = false;
            changed = true;
        }
    }
    if (changed) {
        BumpRevision(true);
    }
    return changed;
}

keel::u32 DockLayout::FindCommonAncestor(keel::u32 nodeA, keel::u32 nodeB) const noexcept {
    if (nodeA >= m_nodes.size() || nodeB >= m_nodes.size()) {
        return kDockInvalidNode;
    }
    keel::SmallArray<keel::u32, 16> pathA;
    keel::u32 cur = nodeA;
    keel::u32 depth = 0u;
    while (cur != kDockInvalidNode && cur < m_nodes.size() && depth < 64u) {
        pathA.push_back(cur);
        cur = FindParentSplit(cur);
        ++depth;
    }
    cur = nodeB;
    depth = 0u;
    while (cur != kDockInvalidNode && cur < m_nodes.size() && depth < 64u) {
        for (keel::usize i = 0u; i < pathA.size(); ++i) {
            if (pathA[i] == cur) {
                return cur;
            }
        }
        cur = FindParentSplit(cur);
        ++depth;
    }
    return kDockInvalidNode;
}

keel::u32 DockLayout::FindGroupSubtree(keel::StringRef group) const noexcept {
    if (group.empty()) {
        return kDockInvalidNode;
    }
    keel::u32 subtree = kDockInvalidNode;
    for (keel::usize i = 0u; i < m_nodes.size(); ++i) {
        const DockNode& n = m_nodes[i];
        if (n.kind != DockNodeKind::Tabs || n.placeholder || n.panelIds.empty()) {
            continue;
        }
        if (n.group.as_ref() != group) {
            continue;
        }
        const keel::u32 idx = keel::as<keel::u32>(i);
        if (subtree == kDockInvalidNode) {
            subtree = idx;
        } else {
            subtree = FindCommonAncestor(subtree, idx);
        }
    }
    return subtree;
}

keel::u32 DockLayout::ResolveEdgeAnchor(
    keel::StringRef centerGroup,
    keel::StringRef fallbackCenterPanel
) const noexcept {
    if (!centerGroup.empty()) {
        const keel::u32 grpSubtree = FindGroupSubtree(centerGroup);
        if (grpSubtree != kDockInvalidNode) {
            return grpSubtree;
        }
    }
    if (!fallbackCenterPanel.empty()) {
        return FindPanelNode(fallbackCenterPanel);
    }
    return kDockInvalidNode;
}

void DockLayout::CollectEdgeRegionNodes(
    DockSide edge,
    keel::u32 anchorIdx,
    keel::SmallArray<keel::u32, 16>& outNodes
) const noexcept {
    outNodes.clear();
    if (edge == DockSide::Center || anchorIdx >= m_nodes.size() || m_rootIndex >= m_nodes.size()) {
        return;
    }
    const Orientation wantOrient = (edge == DockSide::Left || edge == DockSide::Right)
        ? Orientation::Horizontal
        : Orientation::Vertical;
    const bool wantFirst = (edge == DockSide::Left || edge == DockSide::Top);

    keel::u32 cur = anchorIdx;
    keel::u32 depth = 0u;
    while (cur != kDockInvalidNode && cur != m_rootIndex && depth < 64u) {
        const keel::u32 parentIdx = FindParentSplit(cur);
        if (parentIdx == kDockInvalidNode || parentIdx >= m_nodes.size()) {
            break;
        }
        const DockNode& parent = m_nodes[parentIdx];
        if (parent.orientation == wantOrient) {
            const bool curIsSecond = (parent.second == cur);
            const bool curIsFirst = (parent.first == cur);
            if (wantFirst && curIsSecond && parent.first < m_nodes.size()) {
                if (CountSubtreePanelsRec(m_nodes, parent.first) > 0u) {
                    outNodes.push_back(parent.first);
                }
            } else if (!wantFirst && curIsFirst && parent.second < m_nodes.size()) {
                if (CountSubtreePanelsRec(m_nodes, parent.second) > 0u) {
                    outNodes.push_back(parent.second);
                }
            }
        }
        cur = parentIdx;
        ++depth;
    }
}

bool DockLayout::HasEdgeRegion(
    DockSide edge,
    keel::StringRef centerGroup,
    keel::StringRef fallbackCenterPanel
) const noexcept {
    const keel::u32 anchor = ResolveEdgeAnchor(centerGroup, fallbackCenterPanel);
    if (anchor == kDockInvalidNode) {
        return false;
    }
    keel::SmallArray<keel::u32, 16> regionNodes;
    CollectEdgeRegionNodes(edge, anchor, regionNodes);
    return !regionNodes.empty();
}

bool DockLayout::IsEdgeRegionOpen(
    DockSide edge,
    keel::StringRef centerGroup,
    keel::StringRef fallbackCenterPanel
) const noexcept {
    if (HasEmptyEdgeSlot(edge)) {
        return true;
    }
    const keel::u32 anchor = ResolveEdgeAnchor(centerGroup, fallbackCenterPanel);
    if (anchor == kDockInvalidNode) {
        return false;
    }
    keel::SmallArray<keel::u32, 16> regionNodes;
    CollectEdgeRegionNodes(edge, anchor, regionNodes);
    for (keel::usize i = 0u; i < regionNodes.size(); ++i) {
        if (!IsSubtreeCollapsed(regionNodes[i])) {
            return true;
        }
    }
    return false;
}

bool DockLayout::IsPanelInEdgeRegion(
    keel::StringRef panelId,
    DockSide edge,
    keel::StringRef centerGroup,
    keel::StringRef fallbackCenterPanel
) const noexcept {
    const keel::u32 panelNode = FindPanelNode(panelId);
    if (panelNode == kDockInvalidNode) {
        return false;
    }
    const keel::u32 anchor = ResolveEdgeAnchor(centerGroup, fallbackCenterPanel);
    if (anchor == kDockInvalidNode) {
        return false;
    }
    keel::SmallArray<keel::u32, 16> regionNodes;
    CollectEdgeRegionNodes(edge, anchor, regionNodes);
    for (keel::usize i = 0u; i < regionNodes.size(); ++i) {
        if (IsNodeInSubtreeRec(m_nodes, regionNodes[i], panelNode)) {
            return true;
        }
    }
    return false;
}

bool DockLayout::SetEdgeRegionCollapsed(
    DockSide edge,
    bool collapsed,
    keel::StringRef centerGroup,
    keel::StringRef fallbackCenterPanel
) noexcept {
    const keel::u32 anchor = ResolveEdgeAnchor(centerGroup, fallbackCenterPanel);
    if (anchor == kDockInvalidNode) {
        return false;
    }
    keel::SmallArray<keel::u32, 16> regionNodes;
    CollectEdgeRegionNodes(edge, anchor, regionNodes);
    bool changed = false;
    for (keel::usize i = 0u; i < regionNodes.size(); ++i) {
        if (SetNodeCollapsed(regionNodes[i], collapsed)) {
            changed = true;
        }
    }
    return changed;
}

bool DockLayout::ToggleEdgeRegion(
    DockSide edge,
    keel::StringRef centerGroup,
    keel::StringRef fallbackCenterPanel
) noexcept {
    const keel::u32 anchor = ResolveEdgeAnchor(centerGroup, fallbackCenterPanel);
    if (anchor == kDockInvalidNode) {
        return false;
    }
    keel::SmallArray<keel::u32, 16> regionNodes;
    CollectEdgeRegionNodes(edge, anchor, regionNodes);
    if (regionNodes.empty()) {
        return false;
    }
    bool anyExpanded = false;
    for (keel::usize i = 0u; i < regionNodes.size(); ++i) {
        if (!IsSubtreeCollapsed(regionNodes[i])) {
            anyExpanded = true;
            break;
        }
    }
    return SetEdgeRegionCollapsed(edge, anyExpanded, centerGroup, fallbackCenterPanel);
}

keel::u32 DockLayout::FindEmptyEdgeSlot(DockSide edge) const noexcept {
    if (edge == DockSide::Center) {
        return kDockInvalidNode;
    }
    for (keel::usize i = 0u; i < m_nodes.size(); ++i) {
        const DockNode& n = m_nodes[i];
        if (n.kind == DockNodeKind::Tabs && n.placeholder && n.placeholderEdge == edge) {
            return keel::as<keel::u32>(i);
        }
    }
    return kDockInvalidNode;
}

bool DockLayout::OpenEmptyEdgeSlot(
    DockSide edge,
    keel::f32 ratio,
    keel::StringRef centerGroup
) {
    if (edge == DockSide::Center) {
        return false;
    }
    if (HasEmptyEdgeSlot(edge)) {
        return false;
    }
    if (m_rootIndex >= m_nodes.size() || CountSubtreePanelsRec(m_nodes, m_rootIndex) == 0u) {
        return false;
    }

    const bool isHoriz = (edge == DockSide::Left || edge == DockSide::Right);
    const bool isFirst = (edge == DockSide::Left || edge == DockSide::Top);
    const keel::f32 clamped = ClampRatio(ratio);

    keel::u32 targetIdx = m_rootIndex;
    if (!isHoriz && !centerGroup.empty()) {
        const keel::u32 grpSubtree = FindGroupSubtree(centerGroup);
        if (grpSubtree != kDockInvalidNode && grpSubtree < m_nodes.size()) {
            targetIdx = grpSubtree;
        }
    }

    const keel::u32 parentIdx = (targetIdx == m_rootIndex) ? kDockInvalidNode : FindParentSplit(targetIdx);
    const keel::u32 slotIdx = keel::as<keel::u32>(m_nodes.size());
    DockNode slot{};
    slot.kind = DockNodeKind::Tabs;
    slot.placeholder = true;
    slot.placeholderEdge = edge;
    m_nodes.push_back(keel::move(slot));

    const keel::u32 splitIdx = keel::as<keel::u32>(m_nodes.size());
    DockNode split{};
    split.kind = DockNodeKind::Split;
    split.orientation = isHoriz ? Orientation::Horizontal : Orientation::Vertical;
    split.first = isFirst ? slotIdx : targetIdx;
    split.second = isFirst ? targetIdx : slotIdx;
    split.ratio = isFirst ? clamped : ClampRatio(1.0f - clamped);
    m_nodes.push_back(keel::move(split));

    if (parentIdx == kDockInvalidNode) {
        m_rootIndex = splitIdx;
    } else if (m_nodes[parentIdx].first == targetIdx) {
        m_nodes[parentIdx].first = splitIdx;
    } else {
        m_nodes[parentIdx].second = splitIdx;
    }
    BumpRevision(false);
    return true;
}

bool DockLayout::CloseEmptyEdgeSlot(DockSide edge) {
    const keel::u32 slotIdx = FindEmptyEdgeSlot(edge);
    if (slotIdx == kDockInvalidNode) {
        return false;
    }
    if (!RemoveLeafNode(slotIdx)) {
        return false;
    }
    BumpRevision(false);
    return true;
}

bool DockLayout::CloseAllEmptyEdgeSlots() {
    bool removedAny = false;
    for (;;) {
        keel::u32 slotIdx = kDockInvalidNode;
        for (keel::usize i = 0u; i < m_nodes.size(); ++i) {
            if (m_nodes[i].kind == DockNodeKind::Tabs && m_nodes[i].placeholder) {
                slotIdx = keel::as<keel::u32>(i);
                break;
            }
        }
        if (slotIdx == kDockInvalidNode) {
            break;
        }
        if (!RemoveLeafNode(slotIdx)) {
            break;
        }
        removedAny = true;
    }
    if (removedAny) {
        BumpRevision(false);
    }
    return removedAny;
}

bool DockLayout::PruneOccupiedEmptyEdgeSlots(
    keel::StringRef centerGroup,
    keel::StringRef fallbackCenterPanel
) {
    static constexpr DockSide kEdges[4] = {
        DockSide::Left, DockSide::Right, DockSide::Top, DockSide::Bottom
    };
    bool pruned = false;
    for (const DockSide edge : kEdges) {
        if (HasEmptyEdgeSlot(edge) && HasEdgeRegion(edge, centerGroup, fallbackCenterPanel)) {
            if (CloseEmptyEdgeSlot(edge)) {
                pruned = true;
            }
        }
    }
    return pruned;
}

keel::usize DockLayout::SubtreePanelCount(keel::u32 nodeIdx) const noexcept {
    if (nodeIdx >= m_nodes.size()) {
        return 0u;
    }
    return CountSubtreePanelsRec(m_nodes, nodeIdx);
}

bool DockLayout::BringFloatToFront(keel::StringRef id) {
    DockFloatCard* card = FindFloatCard(id);
    if (!card) return false;
    const keel::u32 nextZ = NextZOrder();
    if (card->zOrder + 1u < nextZ || card->minimized) {
        card->zOrder = nextZ;
        card->minimized = false;
        BumpRevision(true);
    }
    return true;
}

bool DockLayout::ExpandPanel(keel::StringRef id, bool fullscreen) {
    if (!IsValidPanelId(id) || !HasPanel(id)) {
        return false;
    }
    SetActivePanel(id);
    if (m_expandedPanelId.as_ref() != id || m_expandedFullscreen != fullscreen) {
        m_expandedPanelId = DockPanelId(id);
        m_expandedFullscreen = fullscreen;
        BumpRevision(false);
    }
    return true;
}

bool DockLayout::SetExpandedFullscreen(bool fullscreen) noexcept {
    if (m_expandedPanelId.empty()) {
        return false;
    }
    if (m_expandedFullscreen != fullscreen) {
        m_expandedFullscreen = fullscreen;
        BumpRevision(false);
    }
    return true;
}

bool DockLayout::RestoreExpanded() noexcept {
    if (m_expandedPanelId.empty()) {
        return false;
    }
    m_expandedPanelId.clear();
    m_expandedFullscreen = false;
    BumpRevision(false);
    return true;
}

bool DockLayout::SetSplitRatio(keel::u32 nodeIdx, keel::f32 ratio) noexcept {
    if (nodeIdx >= m_nodes.size() || m_nodes[nodeIdx].kind != DockNodeKind::Split) {
        return false;
    }
    const keel::f32 clamped = ClampRatio(ratio);
    if (keel::abs(m_nodes[nodeIdx].ratio - clamped) > 1e-5f) {
        m_nodes[nodeIdx].ratio = clamped;
        const bool isSerializableSplit =
            CountSubtreePanelsRec(m_nodes, m_nodes[nodeIdx].first) > 0u &&
            CountSubtreePanelsRec(m_nodes, m_nodes[nodeIdx].second) > 0u;
        BumpRevision(isSerializableSplit);
        return true;
    }
    return false;
}

keel::String DockLayout::SaveLayout() const {
    keel::String out;
    const bool hasRealDocked = (m_rootIndex < m_nodes.size()) && (CountSubtreePanelsRec(m_nodes, m_rootIndex) > 0u);
    if (!hasRealDocked && m_floating.empty()) {
        return out;
    }
    if (m_floating.empty()) {
        SerializeNodeRecursive(*this, m_rootIndex, out);
        return out;
    }

    out.append("D2(");
    if (hasRealDocked) {
        SerializeNodeRecursive(*this, m_rootIndex, out);
    }
    for (const auto& f : m_floating) {
        out.append(";F(");
        out.append(f.panelId.as_ref());
        out.push_back(',');
        AppendCompactFloat(out, f.bounds.x);
        out.push_back(',');
        AppendCompactFloat(out, f.bounds.y);
        out.push_back(',');
        AppendCompactFloat(out, f.bounds.w);
        out.push_back(',');
        AppendCompactFloat(out, f.bounds.h);
        if (f.minimized) {
            out.append(",1");
        }
        out.push_back(')');
    }
    out.push_back(')');
    return out;
}

bool DockLayout::LoadLayout(keel::StringRef serialized) {
    keel::Array<DockNode> parsedNodes;
    keel::u32 parsedRoot = kDockInvalidNode;
    keel::Array<DockFloatCard> parsedFloating;

    LayoutParser parser(serialized);
    if (!parser.Parse(parsedNodes, parsedRoot, parsedFloating)) {
        return false;
    }

    m_nodes = keel::move(parsedNodes);
    m_rootIndex = parsedRoot;
    EnsureAtLeastOneExpanded();
    m_floating = keel::move(parsedFloating);
    m_closedPanels.clear();
    m_closedHistory.clear();
    m_panelGroups.clear();
    m_groupActivePanels.clear();
    m_lastActivePanelId.clear();
    m_expandedPanelId.clear();
    m_expandedFullscreen = false;
    BumpRevision(true);
    return true;
}

} // namespace guikit
