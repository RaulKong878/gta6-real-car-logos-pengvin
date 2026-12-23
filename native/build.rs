fn main() {
    println!("cargo:rerun-if-changed=src/real_car_logos.cpp");
    println!("cargo:rerun-if-changed=include/pengvin_mod.h");
    cc::Build::new()
        .cpp(true)
        .std("c++17")
        .opt_level(2)
        .file("src/real_car_logos.cpp")
        .include("include")
        .flag("-fPIC")
        .flag("-fvisibility=default")
        .flag("-Dpengvin_mod_entry=real_car_logos_cpp_entry")
        .compile("real_car_logos");
    println!("cargo:rustc-link-lib=z");
}
