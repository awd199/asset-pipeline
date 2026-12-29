// Badge in meters with a star-shaped cutout.
$fn = 64;
radius = 0.6;
thickness = 0.12;

module star(r) {
    polygon([for (i = [0:9])
        let(a = 90 + 36*i, d = (i % 2 == 0) ? r : r*0.48)
        [d*cos(a), d*sin(a)]]);
}

module plate() {
    difference() {
        union() {
            cylinder(r = radius, h = thickness);
            translate([0, 0, thickness-0.01])
                difference() {
                    cylinder(h = 0.045, r1 = radius-0.018, r2 = radius-0.035);
                    translate([0, 0, -0.01]) cylinder(h = 0.07, r = radius-0.08);
                }
            for (a = [0:72:288])
                rotate([0, 0, a-90]) translate([0.393, 0, thickness-0.01])
                    cylinder(h = 0.043, r1 = 0.052, r2 = 0.039, $fn = 12);
        }
        translate([0, 0, -0.01]) linear_extrude(thickness+0.02) star(0.43);
    }
}

// The decorated face points forward (+Z after import).
rotate([90, 0, 0]) translate([0, 0, -thickness/2]) plate();
