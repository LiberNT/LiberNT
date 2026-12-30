#include "svgrenderstate.h"

namespace lunasvg {

SVGBlendInfo::SVGBlendInfo(const SVGElement* element)
    : m_clipper(element->clipper())
    , m_masker(element->masker())
    , m_filter(element->filter())
    , m_opacity(element->opacity())
{
}

bool SVGBlendInfo::requiresCompositing(SVGRenderMode mode) const
{
    return (m_clipper && m_clipper->requiresMasking()) || (mode == SVGRenderMode::Painting && (m_masker || m_filter));
}

bool SVGRenderState::hasCycleReference(const SVGElement* element) const
{
    auto current = this;
    do {
        if(element == current->element())
            return true;
        current = current->parent();
    } while(current);
    return false;
}

static bool needsOpacityLayer(const SVGElement* element)
{
    if(element == nullptr)
        return false;
    switch(element->id()) {
    case ElementID::G:
    case ElementID::Svg:
    case ElementID::Symbol:
    case ElementID::Marker:
    case ElementID::Use:
        break;
    default:
        return false;
    }

    int count = 0;
    for(const auto& child : element->children()) {
        if(auto childElement = toSVGElement(child); childElement && !childElement->isHiddenElement())
            ++count;
    }

    return count != 1;
}

void SVGRenderState::beginGroup(const SVGBlendInfo& blendInfo)
{
    auto requiresCompositing = blendInfo.requiresCompositing(m_mode);
    auto opacity = m_mode == SVGRenderMode::Painting ? m_opacity * blendInfo.opacity() : 1.f;
    if(!requiresCompositing && opacity < 1.f && needsOpacityLayer(m_element))
        requiresCompositing = true;
    if(requiresCompositing) {
        m_canvas = Canvas::create(m_canvas->extents());
        m_layerOpacity = opacity;
        m_opacity = 1.f;
    } else {
        m_canvas->save();
        m_opacity = opacity;
    }

    if(!requiresCompositing && blendInfo.clipper()) {
        blendInfo.clipper()->applyClipPath(*this);
    }
}

void SVGRenderState::endGroup(const SVGBlendInfo& blendInfo)
{
    if(m_canvas == m_parent->canvas()) {
        m_canvas->restore();
        return;
    }

    auto opacity = m_mode == SVGRenderMode::Clipping ? 1.f : m_layerOpacity;
    if(blendInfo.clipper())
        blendInfo.clipper()->applyClipMask(*this);
    if(m_mode == SVGRenderMode::Painting && blendInfo.filter()) {
        blendInfo.filter()->applyFilter(*this);
    }

    if(m_mode == SVGRenderMode::Painting && blendInfo.masker()) {
        blendInfo.masker()->applyMask(*this);
    }

    m_parent->m_canvas->blendCanvas(*m_canvas, BlendMode::Src_Over, opacity);
}

} // namespace lunasvg
