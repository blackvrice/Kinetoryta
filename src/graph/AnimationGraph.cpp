#include <kinetoryta/graph/AnimationGraph.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// ---- NodeDef · GraphDef -----------------------------------------------------------------------------------------
NodeDef& NodeDef::set(std::string n, PropertyValue v) {
    for (NodeProperty& p : properties) {
        if (p.name == n) {
            p.value = std::move(v);
            return *this;
        }
    }
    properties.push_back({std::move(n), std::move(v)});
    return *this;
}

const PropertyValue* NodeDef::find(std::string_view n) const noexcept {
    for (const NodeProperty& p : properties) {
        if (p.name == n) {
            return &p.value;
        }
    }
    return nullptr;
}

f32 NodeDef::getFloat(std::string_view n, f32 fb) const noexcept {
    const PropertyValue* v = find(n);
    if (v == nullptr) {
        return fb;
    }
    if (const f32* f = std::get_if<f32>(v)) {
        return *f;
    }
    if (const i32* i = std::get_if<i32>(v)) {
        return static_cast<f32>(*i);
    }
    return fb;
}

i32 NodeDef::getInt(std::string_view n, i32 fb) const noexcept {
    const PropertyValue* v = find(n);
    if (v == nullptr) {
        return fb;
    }
    if (const i32* i = std::get_if<i32>(v)) {
        return *i;
    }
    if (const f32* f = std::get_if<f32>(v)) {
        return static_cast<i32>(std::lround(*f));
    }
    return fb;
}

bool NodeDef::getBool(std::string_view n, bool fb) const noexcept {
    const PropertyValue* v = find(n);
    if (v == nullptr) {
        return fb;
    }
    if (const bool* b = std::get_if<bool>(v)) {
        return *b;
    }
    if (const i32* i = std::get_if<i32>(v)) {
        return *i != 0;
    }
    return fb;
}

std::string_view NodeDef::getString(std::string_view n) const noexcept {
    const PropertyValue* v = find(n);
    if (v == nullptr) {
        return {};
    }
    const std::string* s = std::get_if<std::string>(v);
    return s ? std::string_view(*s) : std::string_view{};
}

Vec2 NodeDef::getVec2(std::string_view n, Vec2 fb) const noexcept {
    const PropertyValue* v = find(n);
    if (v == nullptr) {
        return fb;
    }
    const Vec2* p = std::get_if<Vec2>(v);
    return p ? *p : fb;
}

u32 GraphDef::addNode(NodeType type, std::string n, std::vector<u32> in) {
    NodeDef d;
    d.type = type;
    d.name = std::move(n);
    d.inputs = std::move(in);
    nodes.push_back(std::move(d));
    const u32 i = static_cast<u32>(nodes.size() - 1);
    if (type == NodeType::Output && output == kInvalidIndex) {
        output = i;
    }
    return i;
}

u32 GraphDef::findNode(std::string_view n) const noexcept {
    for (u32 i = 0; i < nodes.size(); ++i) {
        if (nodes[i].name == n) {
            return i;
        }
    }
    return kInvalidIndex;
}

// ---- 메타데이터 -------------------------------------------------------------------------------------------------
namespace {

constexpr const char* kPose[] = {"Pose"};
constexpr const char* kAB[] = {"A", "B"};
constexpr const char* kBaseAdd[] = {"Base", "Additive"};
constexpr const char* kBaseLayer[] = {"Base", "Layer"};
constexpr const char* kBaseOverlay[] = {"Base", "Overlay"};
constexpr const char* kInput[] = {"Input"};
constexpr const char* kState[] = {"Motion"};

constexpr PropertyMeta kClipProps[] = {
    {"clip", PropertyKind::Int, "GraphResources::clips index"},
    {"speed", PropertyKind::Float, "playback speed (default 1)"},
    {"speedParam", PropertyKind::String, "float parameter multiplied into speed"},
    {"loop", PropertyKind::Bool, "loop (default: clip looping flag)"},
    {"startTime", PropertyKind::Float, "start time in seconds"},
    {"rootMotion", PropertyKind::Bool, "extract root motion (default true)"},
};
constexpr PropertyMeta kWeightProps[] = {
    {"weight", PropertyKind::Float, "constant weight 0..1"},
    {"weightParam", PropertyKind::String, "float parameter multiplied into weight"},
};
constexpr PropertyMeta kLayerProps[] = {
    {"layerWeight{i}", PropertyKind::Float, "weight of layer i (i >= 1)"},
    {"layerWeightParam{i}", PropertyKind::String, "float parameter for layer i"},
    {"layerMask{i}", PropertyKind::Int, "GraphResources::masks index for layer i (-1 = none)"},
    {"layerAdditive{i}", PropertyKind::Bool, "layer i is additive"},
};
constexpr PropertyMeta kSpace1DProps[] = {
    {"clip{i}", PropertyKind::Int, "sample clip i"},
    {"position{i}", PropertyKind::Float, "sample position i"},
    {"xParam", PropertyKind::String, "float parameter for the blend position"},
    {"speed", PropertyKind::Float, "playback speed"},
};
constexpr PropertyMeta kSpace2DProps[] = {
    {"clip{i}", PropertyKind::Int, "sample clip i"},
    {"position{i}", PropertyKind::Vector2, "sample position i"},
    {"xParam", PropertyKind::String, "float parameter for x"},
    {"yParam", PropertyKind::String, "float parameter for y"},
    {"speed", PropertyKind::Float, "playback speed"},
};
constexpr PropertyMeta kSmProps[] = {
    {"stateMachine", PropertyKind::Int, "GraphResources::stateMachines index; state.motion = input pin"},
};
constexpr PropertyMeta kSeqProps[] = {
    {"loop", PropertyKind::Bool, "loop the sequence"},
    {"speed", PropertyKind::Float, "playback speed"},
};
constexpr PropertyMeta kSelProps[] = {
    {"index", PropertyKind::Int, "selected input when indexParam is empty"},
    {"indexParam", PropertyKind::String, "int parameter selecting the input"},
    {"fade", PropertyKind::Float, "cross-fade seconds"},
    {"resetOnSwitch", PropertyKind::Bool, "restart the selected input (default true)"},
};
constexpr PropertyMeta kMaskProps[] = {
    {"mask", PropertyKind::Int, "GraphResources::masks index"},
    {"weight", PropertyKind::Float, "overlay weight"},
    {"weightParam", PropertyKind::String, "float parameter multiplied into weight"},
};
constexpr PropertyMeta kIkProps[] = {
    {"algorithm", PropertyKind::Int, "0 TwoBone, 1 CCD, 2 FABRIK, 3 JacobianTranspose, 4 JacobianDLS"},
    {"root", PropertyKind::String, "chain root bone"},
    {"tip", PropertyKind::String, "chain tip bone (end effector)"},
    {"targetParam", PropertyKind::String, "Vector3 parameter: model-space target"},
    {"poleParam", PropertyKind::String, "Vector3 parameter: model-space pole (TwoBone)"},
    {"weight", PropertyKind::Float, "IK weight"},
    {"weightParam", PropertyKind::String, "float parameter multiplied into weight"},
    {"iterations", PropertyKind::Int, "iteration limit"},
    {"tolerance", PropertyKind::Float, "convergence threshold (m)"},
};
constexpr PropertyMeta kConstraintProps[] = {
    {"constraint", PropertyKind::Int, "GraphResources::constraints index"},
    {"weight", PropertyKind::Float, "weight scale"},
    {"weightParam", PropertyKind::String, "float parameter multiplied into weight"},
};
constexpr PropertyMeta kRetargetProps[] = {
    {"retargeter", PropertyKind::Int, "GraphResources::retargeters index"},
    {"clip", PropertyKind::Int, "source-skeleton clip"},
    {"speed", PropertyKind::Float, "playback speed"},
    {"loop", PropertyKind::Bool, "loop"},
};
constexpr PropertyMeta kProcProps[] = {
    {"procedural", PropertyKind::Int, "GraphResources::procedurals index"},
    {"weight", PropertyKind::Float, "blend weight of the procedural result"},
    {"weightParam", PropertyKind::String, "float parameter multiplied into weight"},
};
constexpr PropertyMeta kCustomProps[] = {
    {"factory", PropertyKind::Int, "GraphResources::customNodes index"},
};

const std::array<NodeMetadata, static_cast<usize>(NodeType::Count)> kMeta{{
    {NodeType::Output, "Output", "Graph", "final pose", 1, 1, kPose, {}},
    {NodeType::ClipPlayer, "ClipPlayer", "Source", "plays one clip", 0, 0, {}, kClipProps},
    {NodeType::Blend, "Blend", "Blend", "linear blend of two poses", 2, 2, kAB, kWeightProps},
    {NodeType::AdditiveBlend, "AdditiveBlend", "Blend", "applies an additive pose", 2, 2, kBaseAdd, kWeightProps},
    {NodeType::LayerBlend, "LayerBlend", "Blend", "layers with masks (override/additive)", 1, kUnbounded, kBaseLayer,
     kLayerProps},
    {NodeType::BlendSpace1D, "BlendSpace1D", "Source", "synchronised 1D blend space", 0, 0, {}, kSpace1DProps},
    {NodeType::BlendSpace2D, "BlendSpace2D", "Source", "synchronised 2D blend space (Delaunay)", 0, 0, {},
     kSpace2DProps},
    {NodeType::StateMachine, "StateMachine", "Logic", "state machine; inputs are motions", 1, kUnbounded, kState,
     kSmProps},
    {NodeType::Sequence, "Sequence", "Logic", "plays inputs one after another", 1, kUnbounded, kInput, kSeqProps},
    {NodeType::Selector, "Selector", "Logic", "selects one input by parameter", 1, kUnbounded, kInput, kSelProps},
    {NodeType::PoseCache, "PoseCache", "Utility", "evaluates once, shared by many consumers", 1, 1, kPose, {}},
    {NodeType::BoneMask, "BoneMask", "Blend", "per-bone masked blend", 2, 2, kBaseOverlay, kMaskProps},
    {NodeType::IK, "IK", "Kinematics", "inverse kinematics on the input pose", 1, 1, kPose, kIkProps},
    {NodeType::Constraint, "Constraint", "Kinematics", "constraint stack on the input pose", 1, 1, kPose,
     kConstraintProps},
    {NodeType::Retarget, "Retarget", "Source", "plays a clip of another skeleton, retargeted", 0, 0, {},
     kRetargetProps},
    {NodeType::Procedural, "Procedural", "Procedural", "user callback modifying the pose", 1, 1, kPose, kProcProps},
    {NodeType::Custom, "Custom", "Custom", "user AnimNode", 0, kUnbounded, kInput, kCustomProps},
}};

} // namespace

const NodeMetadata& nodeMetadata(NodeType t) noexcept {
    return kMeta[std::min(static_cast<usize>(t), kMeta.size() - 1)];
}

const char* nodeTypeName(NodeType t) noexcept {
    return nodeMetadata(t).name;
}

// ---- 컴파일 -----------------------------------------------------------------------------------------------------
u32 CompiledGraph::compiledIndex(u32 d) const noexcept {
    return d < m_defToCompiled.size() ? m_defToCompiled[d] : kInvalidIndex;
}

std::vector<u32> CompiledGraph::dependencies(u32 node) const {
    std::vector<u32> out;
    if (node >= m_nodes.size()) {
        return out;
    }
    std::vector<u8> seen(m_nodes.size(), 0);
    std::vector<u32> stack(m_nodes[node].inputs.begin(), m_nodes[node].inputs.end());
    while (!stack.empty()) {
        const u32 v = stack.back();
        stack.pop_back();
        if (seen[v]) {
            continue;
        }
        seen[v] = 1;
        out.push_back(v);
        stack.insert(stack.end(), m_nodes[v].inputs.begin(), m_nodes[v].inputs.end());
    }
    std::sort(out.begin(), out.end());
    return out;
}

namespace {

std::string idx(const std::string& base, u32 i) {
    return base + std::to_string(i);
}

struct CompileCtx {
    const GraphDef& def;
    const Skeleton& skeleton;
    const ParameterLayout& params;
    std::shared_ptr<const ParameterLayout> layout;

    Status error(u32 node, std::string msg) const {
        return makeError(ErrorCode::ValidationFailed, std::move(msg),
                         node < def.nodes.size() ? def.nodes[node].name : std::string("graph"));
    }
    Result<u32> param(u32 node, std::string_view name, std::initializer_list<ParameterType> types) const {
        if (name.empty()) {
            return kInvalidIndex;
        }
        const u32 p = params.find(name);
        if (p == kInvalidIndex) {
            return makeError(ErrorCode::NotFound, "graph parameter not found: " + std::string(name),
                             def.nodes[node].name);
        }
        const ParameterType t = params.parameters()[p].type;
        if (std::find(types.begin(), types.end(), t) == types.end()) {
            return makeError(ErrorCode::ValidationFailed, "graph parameter has the wrong type: " + std::string(name),
                             def.nodes[node].name);
        }
        return p;
    }
    template <class T>
    Result<u32> resource(u32 node, const std::vector<T>& list, i32 index, const char* what) const {
        if (index < 0 || static_cast<usize>(index) >= list.size()) {
            return makeError(ErrorCode::ValidationFailed, std::string("missing resource: ") + what,
                             def.nodes[node].name);
        }
        return static_cast<u32>(index);
    }
};

constexpr std::initializer_list<ParameterType> kNumeric = {ParameterType::Float, ParameterType::Int,
                                                           ParameterType::Bool};

#define KIN_TRY(var, expr)                                                                                             \
    auto var##_r = (expr);                                                                                             \
    if (!var##_r) {                                                                                                    \
        return std::unexpected(var##_r.error());                                                                       \
    }                                                                                                                  \
    const auto var = *var##_r

Status compileNode(const CompileCtx& c, u32 di, CompiledNode& n) {
    const NodeDef& d = c.def.nodes[di];
    const GraphResources& res = c.def.resources;
    n.weight = std::clamp(d.getFloat("weight", 1.f), 0.f, 1.f);
    {
        KIN_TRY(wp, c.param(di, d.getString("weightParam"), kNumeric));
        n.weightParam = wp;
    }
    n.speed = d.getFloat("speed", 1.f);
    {
        KIN_TRY(sp, c.param(di, d.getString("speedParam"), kNumeric));
        n.speedParam = sp;
    }
    if (!std::isfinite(n.speed) || !std::isfinite(d.getFloat("weight", 1.f))) {
        return c.error(di, "speed/weight is not finite");
    }
    switch (d.type) {
    case NodeType::ClipPlayer: {
        KIN_TRY(clip, c.resource(di, res.clips, d.getInt("clip", -1), "clip"));
        n.resource = clip;
        const AnimationClip& ac = *res.clips[clip];
        n.loop = d.getBool("loop", ac.looping());
        n.startTime = d.getFloat("startTime", 0.f);
        n.rootMotion = d.getBool("rootMotion", true);
        auto b = ClipBinding::create(c.skeleton, ac);
        if (!b) {
            return std::unexpected(b.error());
        }
        n.bindings.push_back(*b);
        n.duration = ac.duration() / std::max(std::abs(n.speed), 1e-3f);
        break;
    }
    case NodeType::BlendSpace1D:
    case NodeType::BlendSpace2D: {
        const bool twoD = d.type == NodeType::BlendSpace2D;
        for (u32 i = 0; d.find(idx("clip", i)) != nullptr; ++i) {
            KIN_TRY(clip, c.resource(di, res.clips, d.getInt(idx("clip", i), -1), "blend space clip"));
            if (d.find(idx("position", i)) == nullptr) {
                return c.error(di, "blend space sample has no position");
            }
            n.clips.push_back(clip);
            auto b = ClipBinding::create(c.skeleton, *res.clips[clip]);
            if (!b) {
                return std::unexpected(b.error());
            }
            n.bindings.push_back(*b);
            if (twoD) {
                n.space2D.addSample(d.getVec2(idx("position", i), {}));
            } else {
                n.space1D.addSample(d.getFloat(idx("position", i), 0.f));
            }
            n.duration = std::max(n.duration, res.clips[clip]->duration());
        }
        if (n.clips.empty()) {
            return c.error(di, "blend space has no samples");
        }
        auto st = twoD ? n.space2D.build() : n.space1D.build();
        if (!st) {
            return std::unexpected(st.error());
        }
        KIN_TRY(xp, c.param(di, d.getString("xParam"), kNumeric));
        n.xParam = xp;
        KIN_TRY(yp, c.param(di, d.getString("yParam"), kNumeric));
        n.yParam = yp;
        break;
    }
    case NodeType::LayerBlend:
        for (u32 i = 1; i < d.inputs.size(); ++i) {
            const f32 w = d.getFloat(idx("layerWeight", i), 1.f);
            if (!std::isfinite(w)) {
                return c.error(di, "layer weight is not finite");
            }
            n.layerWeights.push_back(std::clamp(w, 0.f, 1.f));
            KIN_TRY(lp, c.param(di, d.getString(idx("layerWeightParam", i)), kNumeric));
            n.layerWeightParams.push_back(lp);
            const i32 m = d.getInt(idx("layerMask", i), -1);
            if (m >= 0) {
                KIN_TRY(mi, c.resource(di, res.masks, m, "mask"));
                if (res.masks[mi].boneCount() != c.skeleton.boneCount()) {
                    return c.error(di, "mask bone count does not match the skeleton");
                }
                n.layerMasks.push_back(mi);
            } else {
                n.layerMasks.push_back(kInvalidIndex);
            }
            n.layerModes.push_back(d.getBool(idx("layerAdditive", i), false) ? LayerBlendMode::Additive
                                                                              : LayerBlendMode::Override);
        }
        break;
    case NodeType::StateMachine: {
        KIN_TRY(sm, c.resource(di, res.stateMachines, d.getInt("stateMachine", -1), "state machine"));
        auto m = compileStateMachine(res.stateMachines[sm], c.layout);
        if (!m) {
            return std::unexpected(m.error());
        }
        if ((*m)->motionCount() > d.inputs.size()) {
            return c.error(di, "state machine motion index exceeds the node inputs");
        }
        n.resource = sm;
        n.machine = std::move(*m);
        break;
    }
    case NodeType::Sequence:
        n.loop = d.getBool("loop", false);
        break;
    case NodeType::Selector: {
        n.index = d.getInt("index", 0);
        KIN_TRY(ip, c.param(di, d.getString("indexParam"), kNumeric));
        n.indexParam = ip;
        n.fade = std::max(0.f, d.getFloat("fade", 0.f));
        n.resetOnSwitch = d.getBool("resetOnSwitch", true);
        break;
    }
    case NodeType::BoneMask: {
        KIN_TRY(mi, c.resource(di, res.masks, d.getInt("mask", -1), "mask"));
        if (res.masks[mi].boneCount() != c.skeleton.boneCount()) {
            return c.error(di, "mask bone count does not match the skeleton");
        }
        n.resource = mi;
        break;
    }
    case NodeType::IK: {
        const i32 a = d.getInt("algorithm", 0);
        if (a < 0 || a > 4) {
            return c.error(di, "unknown IK algorithm");
        }
        auto chain = makeIkChain(c.skeleton, d.getString("root"), d.getString("tip"));
        if (!chain) {
            return makeError(chain.error().code, chain.error().message, d.name);
        }
        n.chain = std::move(*chain);
        n.twoBone = a == 0;
        if (n.twoBone && n.chain.size() != 3) {
            return c.error(di, "two-bone IK needs a chain of exactly three bones");
        }
        n.algorithm = a == 0 ? IkAlgorithm::Fabrik : static_cast<IkAlgorithm>(a - 1);
        KIN_TRY(tp, c.param(di, d.getString("targetParam"), {ParameterType::Vector3}));
        if (tp == kInvalidIndex) {
            return c.error(di, "IK node needs a Vector3 targetParam");
        }
        n.targetParam = tp;
        KIN_TRY(pp, c.param(di, d.getString("poleParam"), {ParameterType::Vector3}));
        n.poleParam = pp;
        n.iterations = static_cast<u32>(std::clamp(d.getInt("iterations", 16), 1, 1024));
        n.tolerance = std::max(1e-6f, d.getFloat("tolerance", 1e-3f));
        break;
    }
    case NodeType::Constraint: {
        KIN_TRY(ci, c.resource(di, res.constraints, d.getInt("constraint", -1), "constraint stack"));
        if (!res.constraints[ci] || !res.constraints[ci]->compiled()) {
            return c.error(di, "constraint stack is not compiled");
        }
        n.resource = ci;
        break;
    }
    case NodeType::Retarget: {
        KIN_TRY(ri, c.resource(di, res.retargeters, d.getInt("retargeter", -1), "retargeter"));
        KIN_TRY(clip, c.resource(di, res.clips, d.getInt("clip", -1), "clip"));
        const Retargeter& rt = *res.retargeters[ri];
        if (rt.target().boneCount() != c.skeleton.boneCount() || rt.target().id() != c.skeleton.id()) {
            return c.error(di, "retargeter target skeleton is not the graph skeleton");
        }
        auto b = ClipBinding::create(rt.source(), *res.clips[clip]);
        if (!b) {
            return std::unexpected(b.error());
        }
        n.bindings.push_back(*b);
        n.resource = ri;
        n.resource2 = clip;
        n.loop = d.getBool("loop", res.clips[clip]->looping());
        n.duration = res.clips[clip]->duration() / std::max(std::abs(n.speed), 1e-3f);
        break;
    }
    case NodeType::Procedural: {
        KIN_TRY(pi, c.resource(di, res.procedurals, d.getInt("procedural", -1), "procedural"));
        if (!res.procedurals[pi]) {
            return c.error(di, "procedural callback is empty");
        }
        n.resource = pi;
        break;
    }
    case NodeType::Custom: {
        KIN_TRY(fi, c.resource(di, res.customNodes, d.getInt("factory", -1), "custom node factory"));
        if (!res.customNodes[fi]) {
            return c.error(di, "custom node factory is empty");
        }
        n.resource = fi;
        break;
    }
    default:
        break;
    }
    return ok();
}

#undef KIN_TRY

} // namespace

Result<std::shared_ptr<const CompiledGraph>> compileGraph(const GraphDef& def, std::shared_ptr<const Skeleton> skeleton) {
    if (!skeleton) {
        return makeError(ErrorCode::InvalidArgument, "graph needs a skeleton");
    }
    const u32 nd = static_cast<u32>(def.nodes.size());
    if (def.output >= nd || def.nodes[def.output].type != NodeType::Output) {
        return makeError(ErrorCode::ValidationFailed, "graph output must be an Output node", def.name);
    }
    auto layout = ParameterLayout::create(def.parameters);
    if (!layout) {
        return std::unexpected(layout.error());
    }
    // 연결 · 입력 수
    for (u32 i = 0; i < nd; ++i) {
        const NodeDef& n = def.nodes[i];
        if (n.type >= NodeType::Count) {
            return makeError(ErrorCode::ValidationFailed, "unknown node type", n.name);
        }
        const NodeMetadata& m = nodeMetadata(n.type);
        const u32 count = static_cast<u32>(n.inputs.size());
        if (count < m.minInputs || (m.maxInputs != kUnbounded && count > m.maxInputs)) {
            return makeError(ErrorCode::ValidationFailed,
                             std::string("wrong number of inputs for ") + m.name, n.name);
        }
        for (u32 in : n.inputs) {
            if (in >= nd) {
                return makeError(ErrorCode::ValidationFailed, "input is unconnected or out of range", n.name);
            }
            if (def.nodes[in].type == NodeType::Output) {
                return makeError(ErrorCode::ValidationFailed, "an Output node cannot be an input", n.name);
            }
        }
        if (n.type == NodeType::Output && i != def.output) {
            return makeError(ErrorCode::ValidationFailed, "graph has more than one Output node", n.name);
        }
    }
    // 순환 검출 (모든 노드) + 출력에서의 후위 순서
    std::vector<u8> color(nd, 0);
    std::vector<u32> post;
    auto dfs = [&](u32 start, bool record) -> Status {
        if (color[start] != 0) {
            return ok();
        }
        std::vector<std::pair<u32, u32>> st{{start, 0}};
        color[start] = 1;
        while (!st.empty()) {
            auto& [v, k] = st.back();
            if (k < def.nodes[v].inputs.size()) {
                const u32 w = def.nodes[v].inputs[k++];
                if (color[w] == 1) {
                    return makeError(ErrorCode::ValidationFailed, "graph contains a cycle", def.nodes[w].name);
                }
                if (color[w] == 0) {
                    color[w] = 1;
                    st.push_back({w, 0});
                }
            } else {
                color[v] = 2;
                if (record) {
                    post.push_back(v);
                }
                st.pop_back();
            }
        }
        return ok();
    };
    if (auto s = dfs(def.output, true); !s) {
        return std::unexpected(s.error());
    }
    auto g = std::make_shared<CompiledGraph>();
    for (u32 i = 0; i < nd; ++i) {
        if (color[i] == 0) {
            g->m_report.warning(i, "node is not connected to the output: " + def.nodes[i].name);
            if (auto s = dfs(i, false); !s) {
                return std::unexpected(s.error());
            }
        }
    }
    g->m_name = def.name;
    g->m_params = *layout;
    g->m_skeleton = skeleton;
    g->m_resources = def.resources;
    g->m_defToCompiled.assign(nd, kInvalidIndex);
    for (u32 i = 0; i < post.size(); ++i) {
        g->m_defToCompiled[post[i]] = i;
    }
    const CompileCtx ctx{def, *skeleton, **layout, *layout};
    g->m_nodes.resize(post.size());
    for (u32 i = 0; i < post.size(); ++i) {
        CompiledNode& n = g->m_nodes[i];
        const NodeDef& d = def.nodes[post[i]];
        n.type = d.type;
        n.name = d.name;
        n.definitionIndex = post[i];
        for (u32 in : d.inputs) {
            n.inputs.push_back(g->m_defToCompiled[in]);
        }
        if (auto s = compileNode(ctx, post[i], n); !s) {
            return std::unexpected(s.error());
        }
        // 정적 길이: 입력의 최대 (Sequence 는 합)
        if (n.duration == 0.f) {
            for (u32 in : n.inputs) {
                const f32 dd = g->m_nodes[in].duration;
                n.duration = n.type == NodeType::Sequence ? n.duration + dd : std::max(n.duration, dd);
            }
        }
        g->m_order.push_back(i);
    }
    g->m_output = g->m_defToCompiled[def.output];
    // 포즈 버퍼 배정 (마지막 사용 뒤 재사용)
    std::vector<u32> remaining(g->m_nodes.size(), 0);
    for (const CompiledNode& n : g->m_nodes) {
        for (u32 in : n.inputs) {
            ++remaining[in];
        }
    }
    std::vector<u32> freeList;
    for (u32 v : g->m_order) {
        CompiledNode& n = g->m_nodes[v];
        if (n.type != NodeType::Output) {
            if (!freeList.empty()) {
                n.buffer = freeList.back();
                freeList.pop_back();
            } else {
                n.buffer = g->m_bufferCount++;
            }
        }
        for (u32 in : n.inputs) {
            if (--remaining[in] == 0 && g->m_nodes[in].buffer != kInvalidIndex) {
                // 같은 입력이 여러 번 연결되면 마지막에만 풀린다
                freeList.push_back(g->m_nodes[in].buffer);
            }
        }
    }
    return std::shared_ptr<const CompiledGraph>(std::move(g));
}

// ---- 인스턴스 -----------------------------------------------------------------------------------------------------
struct GraphInstance::NodeState {
    Playhead playhead;
    SamplingCache cache;
    std::vector<SamplingCache> caches;
    std::vector<BlendSpaceClip> spaceClips;
    std::vector<RootMotionExtractor> extractors;
    std::array<BlendSample, 3> samples{};
    u32 sampleCount = 0;
    f32 time = 0.f;
    f32 prevNormalized = 0.f;
    f32 normalized = 0.f;
    std::unique_ptr<StateMachineInstance> sm;
    std::unique_ptr<AnimNode> custom;
    std::vector<f32> inputWeights;
    std::vector<PoseLayer> layers;
    u32 active = 0;
    u32 previous = kInvalidIndex;
    f32 fadeTime = 0.f;
    bool started = false;
    Pose sourcePose;
};

GraphInstance::GraphInstance(std::shared_ptr<const CompiledGraph> graph)
    : m_graph(std::move(graph)), m_params(m_graph->parameters()) {
    const Skeleton& sk = *m_graph->skeleton();
    const auto nodes = m_graph->nodes();
    m_state.resize(nodes.size());
    m_weights.assign(nodes.size(), 0.f);
    m_resetFlags.assign(nodes.size(), 0);
    m_debug.assign(nodes.size(), {});
    usize maxInputs = 0;
    for (u32 i = 0; i < nodes.size(); ++i) {
        const CompiledNode& n = nodes[i];
        NodeState& s = m_state[i];
        s.inputWeights.assign(n.inputs.size(), 0.f);
        maxInputs = std::max(maxInputs, n.inputs.size());
        const GraphResources& res = m_graph->resources();
        switch (n.type) {
        case NodeType::ClipPlayer: {
            const AnimationClip& clip = *res.clips[n.resource];
            if (n.rootMotion) {
                s.extractors.emplace_back(clip, *n.bindings[0], sk);
            }
            break;
        }
        case NodeType::BlendSpace1D:
        case NodeType::BlendSpace2D:
            s.caches.resize(n.clips.size());
            for (u32 k = 0; k < n.clips.size(); ++k) {
                s.spaceClips.push_back({res.clips[n.clips[k]].get(), n.bindings[k].get()});
                s.extractors.emplace_back(*res.clips[n.clips[k]], *n.bindings[k], sk);
            }
            break;
        case NodeType::StateMachine:
            s.sm = std::make_unique<StateMachineInstance>(n.machine);
            for (u32 k = 0; k < n.inputs.size(); ++k) {
                s.sm->setMotionDuration(k, nodes[n.inputs[k]].duration);
            }
            break;
        case NodeType::LayerBlend:
            s.layers.resize(n.inputs.size() - 1);
            break;
        case NodeType::Retarget:
            s.sourcePose.setRest(res.retargeters[n.resource]->source());
            if (n.rootMotion) {
                s.extractors.emplace_back(*res.clips[n.resource2], *n.bindings[0], res.retargeters[n.resource]->source());
            }
            break;
        case NodeType::Custom:
            s.custom = res.customNodes[n.resource]();
            break;
        default:
            break;
        }
    }
    m_buffers.assign(m_graph->poseBufferCount(), Pose(sk));
    m_scratch.setRest(sk);
    m_inputScratch.reserve(maxInputs);
    m_acc.begin(sk.boneCount());
    reset();
}

GraphInstance::~GraphInstance() = default;
GraphInstance::GraphInstance(GraphInstance&&) noexcept = default;
GraphInstance& GraphInstance::operator=(GraphInstance&&) noexcept = default;

void GraphInstance::reset() {
    for (u32 i = 0; i < m_state.size(); ++i) {
        m_resetFlags[i] = 1;
        NodeState& s = m_state[i];
        s.started = false;
        if (s.sm) {
            s.sm->reset();
        }
    }
    m_params.reset();
    m_rootMotion = {};
}

const StateMachineInstance* GraphInstance::stateMachine(u32 node) const noexcept {
    return node < m_state.size() ? m_state[node].sm.get() : nullptr;
}

void GraphInstance::resetSubtree(u32 node) {
    // 깊이 우선 (재귀 깊이는 그래프 깊이 — 작다)
    if (m_resetFlags[node]) {
        return;
    }
    m_resetFlags[node] = 1;
    for (u32 in : m_graph->nodes()[node].inputs) {
        resetSubtree(in);
    }
}

namespace {
f32 paramWeight(const ParameterSet& p, f32 base, u32 param) noexcept {
    return param == kInvalidIndex ? base : std::clamp(base * p.getFloat(param), 0.f, 1.f);
}
} // namespace

void GraphInstance::propagate(f32 dt) {
    const auto nodes = m_graph->nodes();
    const auto order = m_graph->executionOrder();
    std::fill(m_weights.begin(), m_weights.end(), 0.f);
    m_weights[m_graph->outputNode()] = 1.f;
    for (usize oi = order.size(); oi-- > 0;) {
        const u32 v = order[oi];
        const CompiledNode& n = nodes[v];
        NodeState& s = m_state[v];
        const f32 w = m_weights[v];
        m_debug[v].weight = w;
        if (w <= 0.f || n.inputs.empty()) {
            continue;
        }
        if (m_resetFlags[v]) {
            s.started = false; // 시퀀스 · 선택: 처음부터
            if (s.sm) {
                s.sm->reset();
            }
        }
        std::fill(s.inputWeights.begin(), s.inputWeights.end(), 0.f);
        auto& iw = s.inputWeights;
        u32 heaviest = 0;
        switch (n.type) {
        case NodeType::Blend: {
            const f32 a = paramWeight(m_params, n.weight, n.weightParam);
            iw[0] = 1.f - a;
            iw[1] = a;
            break;
        }
        case NodeType::AdditiveBlend:
        case NodeType::BoneMask:
            iw[0] = 1.f;
            iw[1] = paramWeight(m_params, n.weight, n.weightParam);
            break;
        case NodeType::LayerBlend:
            iw[0] = 1.f;
            for (u32 k = 1; k < iw.size(); ++k) {
                iw[k] = paramWeight(m_params, n.layerWeights[k - 1], n.layerWeightParams[k - 1]);
            }
            break;
        case NodeType::StateMachine: {
            s.sm->update(dt, m_params, nullptr);
            f32 best = -1.f;
            for (const ActiveMotion& m : s.sm->output().motions) {
                if (m.motion < iw.size()) {
                    iw[m.motion] += m.weight;
                    if (m.entered) {
                        resetSubtree(n.inputs[m.motion]);
                    }
                    if (m.weight > best) {
                        best = m.weight;
                        heaviest = m.motion;
                    }
                }
            }
            break;
        }
        case NodeType::Selector: {
            const i32 maxI = static_cast<i32>(n.inputs.size()) - 1;
            const u32 want = static_cast<u32>(std::clamp(
                n.indexParam == kInvalidIndex ? n.index : m_params.getInt(n.indexParam), 0, maxI));
            if (!s.started) {
                s.active = want;
                s.previous = kInvalidIndex;
                s.started = true;
            } else if (want != s.active) {
                s.previous = n.fade > 0.f ? s.active : kInvalidIndex;
                s.active = want;
                s.fadeTime = 0.f;
                if (n.resetOnSwitch) {
                    resetSubtree(n.inputs[want]);
                }
            }
            s.fadeTime += dt;
            const f32 f = n.fade > 0.f && s.previous != kInvalidIndex ? std::min(1.f, s.fadeTime / n.fade) : 1.f;
            if (f >= 1.f) {
                s.previous = kInvalidIndex;
            }
            iw[s.active] = f;
            if (s.previous != kInvalidIndex) {
                iw[s.previous] += 1.f - f;
            }
            heaviest = s.active;
            break;
        }
        case NodeType::Sequence: {
            f32 total = 0.f;
            for (u32 in : n.inputs) {
                total += nodes[in].duration;
            }
            if (!s.started) {
                s.started = true;
                s.time = 0.f;
                s.active = 0;
            } else {
                s.time += dt * n.speed;
            }
            if (total > 0.f) {
                s.time = n.loop ? std::fmod(std::max(s.time, 0.f), total) : std::clamp(s.time, 0.f, total);
            }
            f32 start = 0.f;
            u32 k = 0;
            for (; k + 1 < n.inputs.size(); ++k) {
                const f32 dd = nodes[n.inputs[k]].duration;
                if (s.time < start + dd) {
                    break;
                }
                start += dd;
            }
            if (k != s.active) {
                s.active = k;
                resetSubtree(n.inputs[k]);
            }
            iw[k] = 1.f;
            heaviest = k;
            s.normalized = total > 0.f ? s.time / total : 0.f;
            break;
        }
        case NodeType::Custom: {
            GraphContext ctx{m_graph->skeleton().get(), &m_params, dt, w};
            s.custom->update(ctx);
            for (u32 k = 0; k < iw.size(); ++k) {
                iw[k] = std::max(0.f, s.custom->inputWeight(k));
            }
            break;
        }
        default:
            iw[0] = 1.f;
            break;
        }
        m_debug[v].activeInput = heaviest;
        for (u32 k = 0; k < n.inputs.size(); ++k) {
            if (iw[k] > 0.f) {
                m_weights[n.inputs[k]] += w * iw[k];
            }
        }
    }
}

namespace {

void accumulateRoot(RootMotionDelta& acc, f32& accW, const RootMotionDelta& d, f32 w) noexcept {
    if (w <= 0.f) {
        return;
    }
    accW += w;
    acc = blend(acc, d, w / accW);
}

// 정규화 시간 구간 [from, to) (루프면 감싼다) 을 클립 시간 구간으로
u32 normalizedSegments(f32 from, f32 to, f32 duration, std::array<TimeSegment, 2>& out) noexcept {
    if (to >= from) {
        out[0] = {from * duration, to * duration, false, 0};
        return 1;
    }
    out[0] = {from * duration, duration, false, 0};
    out[1] = {0.0, to * duration, true, 1};
    return 2;
}

} // namespace

void GraphInstance::advance(u32 v, f32 dt, EventQueue* events) {
    const CompiledNode& n = m_graph->nodes()[v];
    NodeState& s = m_state[v];
    const f32 w = m_weights[v];
    const GraphResources& res = m_graph->resources();
    const bool reset = m_resetFlags[v] != 0;
    switch (n.type) {
    case NodeType::ClipPlayer:
    case NodeType::Retarget: {
        const AnimationClip& clip = *res.clips[n.type == NodeType::Retarget ? n.resource2 : n.resource];
        const f32 speed = n.speedParam == kInvalidIndex ? n.speed : n.speed * m_params.getFloat(n.speedParam);
        s.playhead.setSpeed(speed);
        if (reset) {
            s.playhead.setDuration(clip.duration());
            s.playhead.setLoopMode(n.loop ? LoopMode::Loop : LoopMode::Once);
            s.playhead.play(); // 시작점의 이벤트도 낸다
            if (n.startTime != 0.f) {
                s.playhead.seek(n.startTime); // 시작점을 옮기면 그 시각의 이벤트는 내지 않는다 (seek 정책)
            }
            s.cache.reset();
        }
        const PlayheadStep step = s.playhead.advance(dt);
        if (events != nullptr) {
            collectEvents(clip.events(), step, v, w, m_policy, *events);
        }
        if (!s.extractors.empty() && s.extractors[0].valid()) {
            const RootMotionDelta d = s.extractors[0].delta(step);
            accumulateRoot(m_rootMotion, m_rootWeight,
                           n.type == NodeType::Retarget ? res.retargeters[n.resource]->retargetRootMotion(d) : d, w);
        }
        m_debug[v].time = static_cast<f32>(s.playhead.time());
        m_debug[v].normalizedTime = static_cast<f32>(s.playhead.normalizedTime());
        break;
    }
    case NodeType::BlendSpace1D:
    case NodeType::BlendSpace2D: {
        if (reset) {
            s.normalized = 0.f;
            for (auto& c : s.caches) {
                c.reset();
            }
        }
        const f32 x = n.xParam == kInvalidIndex ? 0.f : m_params.getFloat(n.xParam);
        const f32 y = n.yParam == kInvalidIndex ? 0.f : m_params.getFloat(n.yParam);
        s.sampleCount = n.type == NodeType::BlendSpace1D ? n.space1D.evaluate(x, s.samples)
                                                         : n.space2D.evaluate({x, y}, s.samples);
        std::array<f32, 3> durs{};
        for (u32 k = 0; k < s.sampleCount; ++k) {
            durs[k] = res.clips[n.clips[s.samples[k].index]]->duration();
        }
        const f32 synced = syncedDuration({s.samples.data(), s.sampleCount}, {durs.data(), s.sampleCount});
        s.prevNormalized = s.normalized;
        if (synced > 1e-6f) {
            s.normalized += dt * n.speed / synced;
            s.normalized -= std::floor(s.normalized);
        }
        for (u32 k = 0; k < s.sampleCount; ++k) {
            const u32 si = s.samples[k].index;
            const f32 sw = s.samples[k].weight * w;
            std::array<TimeSegment, 2> segs{};
            const u32 cnt = normalizedSegments(s.prevNormalized, s.normalized, durs[k], segs);
            for (u32 q = 0; q < cnt; ++q) {
                if (events != nullptr) {
                    collectEvents(res.clips[n.clips[si]]->events(), segs[q], v, sw, m_policy, *events);
                }
                if (s.extractors[si].valid()) {
                    accumulateRoot(m_rootMotion, m_rootWeight,
                                   s.extractors[si].delta(static_cast<f32>(segs[q].from), static_cast<f32>(segs[q].to)),
                                   sw);
                }
            }
        }
        m_debug[v].normalizedTime = s.normalized;
        break;
    }
    case NodeType::Procedural:
        if (reset) {
            s.time = 0.f;
        }
        s.time += dt;
        m_debug[v].time = s.time;
        break;
    case NodeType::Custom:
        if (reset && s.custom) {
            s.custom->reset();
        }
        break;
    case NodeType::Sequence:
        m_debug[v].time = s.time;
        m_debug[v].normalizedTime = s.normalized;
        break;
    case NodeType::StateMachine:
        m_debug[v].normalizedTime = s.sm->stateNormalizedTime();
        m_debug[v].time = static_cast<f32>(s.sm->currentState());
        break;
    default:
        break;
    }
}

void GraphInstance::update(f32 dt, EventQueue* events) {
    if (!std::isfinite(dt)) {
        dt = 0.f;
    }
    m_rootMotion = {};
    m_rootWeight = 0.f;
    propagate(dt);
    for (u32 v : m_graph->executionOrder()) {
        if (m_weights[v] > 0.f) {
            advance(v, dt, events);
        }
        m_resetFlags[v] = 0;
    }
    if (events != nullptr) {
        // 상태 진입 · 전환 이벤트: 이번 갱신에 진입한 상태 (StateMachineOutput.entered)
        for (u32 v : m_graph->executionOrder()) {
            const NodeState& s = m_state[v];
            if (s.sm && m_weights[v] > 0.f) {
                for (const ActiveMotion& m : s.sm->output().motions) {
                    if (m.entered) {
                        EventRecord r;
                        r.name = kStateEnterEvent;
                        r.source = v;
                        r.eventIndex = s.sm->currentState();
                        r.payload.tag = s.sm->machine()->states()[s.sm->currentState()].name;
                        r.weight = m.weight;
                        events->push(r);
                    }
                }
            }
        }
    }
    if (m_params.layout() != nullptr) {
        // 트리거는 한 갱신 동안만 유효 (쓰이지 않은 것도) — 그래프 규칙
        m_params.clearTriggers();
    }
}

void GraphInstance::evaluateNode(u32 v, const BoneMask* lodMask) {
    const CompiledNode& n = m_graph->nodes()[v];
    NodeState& s = m_state[v];
    const Skeleton& sk = *m_graph->skeleton();
    const GraphResources& res = m_graph->resources();
    Pose* out = n.buffer != kInvalidIndex ? &m_buffers[n.buffer] : nullptr;
    auto in = [&](u32 k) -> const Pose& { return m_buffers[m_graph->nodes()[n.inputs[k]].buffer]; };
    const f32 w = m_weights[v];
    switch (n.type) {
    case NodeType::Output:
        break;
    case NodeType::ClipPlayer: {
        const AnimationClip& clip = *res.clips[n.resource];
        if (clip.additive()) {
            out->setIdentity(); // 덧셈 클립: 트랙 없는 뼈는 단위 (변화 없음)
        } else {
            out->setRest(sk);
        }
        sampleClip(clip, *n.bindings[0], static_cast<f32>(s.playhead.time()), *out, &s.cache, lodMask);
        break;
    }
    case NodeType::BlendSpace1D:
    case NodeType::BlendSpace2D:
        sampleBlendSpace(s.spaceClips, {s.samples.data(), s.sampleCount}, s.normalized, sk, m_scratch, m_acc, *out);
        break;
    case NodeType::Blend: {
        const f32 a = s.inputWeights[1];
        if (a <= 0.f) {
            out->copyFrom(in(0));
        } else if (a >= 1.f) {
            out->copyFrom(in(1));
        } else {
            blendPoses(in(0), in(1), a, *out);
        }
        break;
    }
    case NodeType::AdditiveBlend:
        out->copyFrom(in(0));
        if (s.inputWeights[1] > 0.f) {
            applyAdditivePose(*out, in(1), s.inputWeights[1]);
        }
        break;
    case NodeType::BoneMask:
        out->copyFrom(in(0));
        if (s.inputWeights[1] > 0.f) {
            blendPosesMasked(*out, in(1), s.inputWeights[1], res.masks[n.resource], *out);
        }
        break;
    case NodeType::LayerBlend: {
        out->copyFrom(in(0));
        u32 used = 0;
        for (u32 k = 1; k < n.inputs.size(); ++k) {
            if (s.inputWeights[k] > 0.f) {
                PoseLayer& l = s.layers[used++];
                l.pose = &in(k);
                l.weight = s.inputWeights[k];
                l.mode = n.layerModes[k - 1];
                l.mask = n.layerMasks[k - 1] == kInvalidIndex ? nullptr : &res.masks[n.layerMasks[k - 1]];
            }
        }
        applyLayers(*out, {s.layers.data(), used});
        break;
    }
    case NodeType::StateMachine:
    case NodeType::Selector:
    case NodeType::Sequence:
    case NodeType::Custom: {
        if (n.type == NodeType::Custom) {
            m_inputScratch.clear();
            for (u32 k = 0; k < n.inputs.size(); ++k) {
                m_inputScratch.push_back(s.inputWeights[k] > 0.f ? &in(k) : nullptr);
            }
            GraphContext ctx{&sk, &m_params, 0.f, w};
            s.custom->evaluate(ctx, m_inputScratch, *out);
            break;
        }
        u32 count = 0, single = 0;
        for (u32 k = 0; k < n.inputs.size(); ++k) {
            if (s.inputWeights[k] > 0.f) {
                ++count;
                single = k;
            }
        }
        if (count == 0) {
            out->setRest(sk);
        } else if (count == 1) {
            out->copyFrom(in(single));
        } else {
            m_acc.begin(sk.boneCount());
            for (u32 k = 0; k < n.inputs.size(); ++k) {
                if (s.inputWeights[k] > 0.f) {
                    m_acc.add(in(k), s.inputWeights[k]);
                }
            }
            out->copyFrom(in(single));
            m_acc.finish(*out);
        }
        break;
    }
    case NodeType::PoseCache:
        out->copyFrom(in(0));
        break;
    case NodeType::IK: {
        out->copyFrom(in(0));
        const f32 iw = paramWeight(m_params, n.weight, n.weightParam);
        if (iw <= 0.f) {
            break;
        }
        const Vec3 target = m_params.getVector(n.targetParam);
        if (n.twoBone) {
            const bool usePole = n.poleParam != kInvalidIndex;
            solveTwoBone(sk, *out, n.chain.bones[0], n.chain.bones[1], n.chain.bones[2], target,
                         usePole ? m_params.getVector(n.poleParam) : Vec3{}, usePole, iw, n.tolerance);
        } else {
            IkSettings st;
            st.maxIterations = n.iterations;
            st.tolerance = n.tolerance;
            st.weight = iw;
            (void)solveIk(n.algorithm, sk, *out, n.chain, target, st);
        }
        break;
    }
    case NodeType::Constraint: {
        out->copyFrom(in(0));
        const f32 cw = paramWeight(m_params, n.weight, n.weightParam);
        res.constraints[n.resource]->evaluate(sk, *out, m_constraintScratch, cw);
        break;
    }
    case NodeType::Retarget: {
        const Retargeter& rt = *res.retargeters[n.resource];
        s.sourcePose.setRest(rt.source());
        sampleClip(*res.clips[n.resource2], *n.bindings[0], static_cast<f32>(s.playhead.time()), s.sourcePose,
                   &s.cache);
        out->setRest(sk);
        rt.retarget(s.sourcePose, *out, m_retargetScratch);
        break;
    }
    case NodeType::Procedural: {
        out->copyFrom(in(0));
        const f32 pw = paramWeight(m_params, n.weight, n.weightParam);
        if (pw <= 0.f) {
            break;
        }
        GraphContext ctx{&sk, &m_params, 0.f, w};
        res.procedurals[n.resource](ctx, s.time, *out);
        if (pw < 1.f) {
            blendPoses(in(0), *out, pw, *out);
        }
        break;
    }
    case NodeType::Count:
        break;
    }
}

void GraphInstance::evaluate(Pose& out, const BoneMask* lodMask) {
    const u64 start = nowNanoseconds();
    const Skeleton& sk = *m_graph->skeleton();
    if (out.boneCount() != sk.boneCount()) {
        out.setRest(sk);
    }
    for (u32 v : m_graph->executionOrder()) {
        NodeDebugInfo& dbg = m_debug[v];
        dbg.evaluated = m_weights[v] > 0.f;
        if (!dbg.evaluated) {
            continue;
        }
        const u64 t0 = m_profiling ? nowNanoseconds() : 0;
        evaluateNode(v, lodMask);
        if (m_profiling) {
            dbg.nanoseconds = nowNanoseconds() - t0;
        }
    }
    const CompiledNode& o = m_graph->nodes()[m_graph->outputNode()];
    out.copyFrom(m_buffers[m_graph->nodes()[o.inputs[0]].buffer]);
    m_lastEvalNs = nowNanoseconds() - start;
}

usize GraphInstance::memoryBytes() const noexcept {
    usize b = sizeof(*this) + m_state.size() * sizeof(NodeState);
    for (const Pose& p : m_buffers) {
        b += p.boneCount() * (sizeof(Vec3) * 2 + sizeof(Quat));
    }
    return b;
}

} // namespace kinetoryta
