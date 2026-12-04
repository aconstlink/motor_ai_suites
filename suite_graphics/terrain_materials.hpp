#pragma once

#include <motor/format/global.h>
#include <motor/format/module_registry.hpp>
#include <motor/format/future_items.hpp>
#include <motor/io/database.h>
#include <motor/graphics/object/image_object.h>
#include <motor/graphics/variable/variable_set.hpp>
#include <motor/graphics/frontend/gen4/frontend.hpp>
#include <array>
#include <cstring>
#include <vector>

namespace sample {
class terrain_materials {
    using image = motor::graphics::image_t;
    using object = motor::graphics::image_object_t;
    std::array<object,6> maps;
    static constexpr char const *names[]={"rock_color","rock_normal","soil_color","soil_normal","gravel_color","gravel_normal"};
    // Motor's image-object path supplies a single mip level. Store the filtered
    // levels side by side; the MSL shader interpolates between adjacent levels.
    static image atlas(image const &src) {
        unsigned const w=unsigned(src.get_dims().x());
        image dst(image::dims_t(2*w,w));
        dst.update([&](auto*,auto const&,void *raw){
            auto *out=static_cast<unsigned char*>(raw);
            std::memset(out,0,size_t(2*w)*w*4);
            auto *in=static_cast<unsigned char const*>(src.get_image_ptr());
            std::vector<unsigned char> level(in,in+size_t(w)*w*4);
            for(unsigned size=w, x=0;;x+=size,size/=2){
                for(unsigned y=0;y<size;++y)
                    std::memcpy(out+4*(size_t(y)*2*w+x),level.data()+4*size_t(y)*size,4*size);
                if(size==1) break;
                unsigned half=size/2;
                for(unsigned j=0;j<half;++j) for(unsigned i=0;i<half;++i) for(unsigned c=0;c<4;++c){
                    size_t k=(size_t(j)*2*size+i*2)*4+c;
                    level[(size_t(j)*half+i)*4+c]=static_cast<unsigned char>(
                        (level[k]+level[k+4]+level[k+4*size]+level[k+4*size+4]+2)/4);
                }
            }
        });
        return dst;
    }
public:
    bool load(){
        namespace g=motor::graphics;
        auto db=motor::shared(motor::io::database_t(motor::io::path_t(MOTOR_ALPINE_MATERIALS),"./","alpine"));
        auto reg=motor::format::global::register_default_modules(motor::shared(motor::format::module_registry_t()));
        char const *files[]={"rock_face_03_Diffuse.jpg","rock_face_03_nor_gl.jpg","forest_floor_Diffuse.jpg","forest_floor_nor_gl.jpg","gravel_floor_Diffuse.jpg","gravel_floor_nor_gl.jpg"};
        bool ok=true;
        for(size_t i=0;i<maps.size() && ok;++i){
            auto *item=reg->import_from(motor::io::location_t(files[i]),db).get();
            auto *pic=dynamic_cast<motor::format::image_item*>(item);
            ok=pic && pic->img && pic->img->get_dims().x()==1024 && pic->img->get_dims().y()==1024 &&
                pic->img->get_image_format()==g::image_format::rgba;
            if(ok){
                maps[i]=object(names[i],atlas(*pic->img));
                maps[i].set_filter(g::texture_filter_mode::min_filter,g::texture_filter_type::linear)
                    .set_filter(g::texture_filter_mode::mag_filter,g::texture_filter_type::linear);
            }
            else motor::log::global_t::error(motor::string_t("Invalid terrain texture: ")+files[i]);
            if(item){item->release();motor::release(motor::move(item));}
        }
        motor::release(motor::move(reg)); motor::release(motor::move(db)); return ok;
    }
    void bind(motor::graphics::variable_set_t &vars) const {
        for(auto name:names) vars.texture_variable(name)->set(name);
    }
    void configure(motor::graphics::gen4::frontend_ptr_t fe){for(auto &m:maps) fe->configure<object>(&m);}
    void release(motor::graphics::gen4::frontend_ptr_t fe){for(auto &m:maps) fe->release<object>(&m);}
};
}
