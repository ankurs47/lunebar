import GObject from 'gi://GObject';
import Gdk from 'gi://Gdk?version=4.0';

const MyPaintable = GObject.registerClass({
    Implements: [Gdk.Paintable],
}, class MyPaintable extends GObject.Object {
    vfunc_get_intrinsic_aspect_ratio() {
        return 1.5;
    }
});

// Calls the C wrapper gdk_paintable_get_intrinsic_aspect_ratio(), which calls the JS vfunc above
print(new MyPaintable().get_intrinsic_aspect_ratio());
