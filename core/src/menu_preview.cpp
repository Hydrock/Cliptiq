#include "cliptiq/native_menu.hpp"
#include <algorithm>
#include <cmath>
namespace cliptiq {
namespace {
// In the wire's coordinate system each bend is a semicircle between
// parallel runs. The two free ends have round caps.
bool on_paperclip(double x, double y) {
  constexpr double radius = 1.2;
  auto run = [&](double left, double right, double height) {
    const double dx = x - std::clamp(x, left, right), dy = y - height;
    return dx * dx + dy * dy <= radius * radius;
  };
  auto bend = [&](double cx, double cy, double r) {
    const double dx = x - cx, dy = y - cy;
    const double d = dx * dx + dy * dy;
    return d >= (r-radius)*(r-radius) && d <= (r+radius)*(r+radius);
  };
  return run(-5, 4, 6) || (x < -5 && bend(-5, 0, 6)) ||
         run(-5, 7, -6) || (x > 7 && bend(7, -2, 4)) ||
         run(-4, 7, 2) || (x < -4 && bend(-4, 0, 2)) || run(-4, 5, -2);
}
} // namespace

MenuImage paperclip_icon(unsigned size, bool update_available, bool dark_background) {
  size = std::clamp(size, 16u, 64u);
  MenuImage icon{size, size, Bytes(size_t(size)*size*4)};
  const unsigned ink = dark_background ? 248 : 32;
  constexpr unsigned samples = 4;
  constexpr double diagonal = 0.7071067811865476;
  for (unsigned y = 0; y < size; ++y) {
    for (unsigned x = 0; x < size; ++x) {
      unsigned coverage = 0;
      for (unsigned sy = 0; sy < samples; ++sy) {
        for (unsigned sx = 0; sx < samples; ++sx) {
          const double u = (x + (sx + 0.5)/samples)*24/size - 12;
          const double v = (y + (sy + 0.5)/samples)*24/size - 12.4;
          coverage += on_paperclip((u-v)*diagonal, (u+v)*diagonal);
        }
      }
      if (!coverage) continue;
      const auto p = (size_t(y)*size+x)*4;
      icon.rgba[p] = update_available ? 22 : ink;
      icon.rgba[p+1] = update_available ? 121 : ink;
      icon.rgba[p+2] = update_available ? 245 : ink;
      icon.rgba[p+3] = static_cast<unsigned char>((coverage*255+8)/16);
    }
  }
  return icon;
}

MenuImage tray_icon(unsigned size, bool update_available){
  size=std::clamp(size,16u,64u);
  MenuImage icon{size,size,Bytes(size_t(size)*size*4)};
  // One clipboard silhouette with light paper and a dark outline. Both tones
  // are always present, so no theme detection or alternate asset is needed.
  for(unsigned y=0;y<size;++y)for(unsigned x=0;x<size;++x){
    unsigned coverage=0, paper_samples=0;
    for(unsigned sy=0;sy<4;++sy)for(unsigned sx=0;sx<4;++sx){
      double u=(x+(sx+.5)/4)*16/size,v=(y+(sy+.5)/4)*16/size;
      auto rect=[&](double l,double t,double r,double b){return u>=l&&u<r&&v>=t&&v<b;};
      bool body=rect(3,3,13,15)&&!(rect(3,3,4,4)||rect(12,3,13,4)||rect(3,14,4,15)||rect(12,14,13,15));
      bool clip=rect(5,1,11,5);
      if(!body&&!clip)continue;
      bool paper=rect(4,4,12,14);
      bool line=rect(6,7,10,8)||rect(6,9,10,10)||rect(6,11,9,12);
      bool light=clip?rect(6,2,10,4):(paper&&!line);
      if (light) ++paper_samples;
      ++coverage;
    }
    if (!coverage) continue;
    const auto p = (size_t(y)*size+x)*4;
    auto channel = [&](unsigned ink) {
      return static_cast<unsigned char>((248*paper_samples + ink*(coverage-paper_samples))/coverage);
    };
    icon.rgba[p] = channel(update_available ? 0 : 38);
    icon.rgba[p+1] = channel(update_available ? 112 : 38);
    icon.rgba[p+2] = channel(update_available ? 235 : 38);
    icon.rgba[p+3] = static_cast<unsigned char>((coverage*255+8)/16);
  }
  return icon;
}
std::optional<MenuImage> menu_preview(const MenuItem &item,
                                      const NativeMenuOptions &o,
                                      const MenuPreviewProvider &provider) {
  if (!item.preview || !o.preview_width || !o.preview_height ||
      o.preview_width > 512 || o.preview_height > 512)
    return {};
  MenuImage source;
  if (item.preview->rgba) {
    auto c = *item.preview->rgba;
    source = {16, 16, Bytes(16 * 16 * 4)};
    for (size_t i = 0; i < source.rgba.size(); i += 4) {
      source.rgba[i] = c >> 24;
      source.rgba[i + 1] = c >> 16;
      source.rgba[i + 2] = c >> 8;
      source.rgba[i + 3] = c;
    }
  } else {
    if (!provider)
      return {};
    try {
      auto image = provider(*item.preview);
      if (!image)
        return {};
      source = std::move(*image);
    } catch (...) {
      return {};
    }
  }
  if (!source.width || !source.height || source.width > 512 ||
      source.height > 512 ||
      source.rgba.size() != size_t(source.width) * source.height * 4)
    return {};
  double scale = std::min({1., double(o.preview_width) / source.width,
                           double(o.preview_height) / source.height});
  unsigned width = std::max(1u, unsigned(source.width * scale)),
           height = std::max(1u, unsigned(source.height * scale));
  MenuImage out{width, height, Bytes(size_t(width) * height * 4)};
  for (unsigned y = 0; y < height; ++y)
    for (unsigned x = 0; x < width; ++x) {
      auto a = (size_t(y) * width + x) * 4;
      auto b = (size_t(y) * source.height / height * source.width +
                size_t(x) * source.width / width) *
               4;
      std::copy_n(source.rgba.data() + b, 4, out.rgba.data() + a);
    }
  return out;
}
MenuImage scale_menu_image(const MenuImage &source, unsigned dpi) {
  if (!source.width || !source.height || source.width > 512 ||
      source.height > 512 ||
      source.rgba.size() != size_t(source.width) * source.height * 4 ||
      dpi < 48 || dpi > 384)
    return {};
  unsigned width = std::min(512u, std::max(1u, source.width * dpi / 96)),
           height = std::min(512u, std::max(1u, source.height * dpi / 96));
  MenuImage out{width, height, Bytes(size_t(width) * height * 4)};
  for (unsigned y = 0; y < height; ++y)
    for (unsigned x = 0; x < width; ++x) {
      size_t a = (size_t(y) * width + x) * 4,
             b = (size_t(y) * source.height / height * source.width +
                  size_t(x) * source.width / width) *
                 4;
      std::copy_n(source.rgba.data() + b, 4, out.rgba.data() + a);
    }
  return out;
}
} // namespace cliptiq
