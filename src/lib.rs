// Cargo cdylib shell: exports only `pengvin_mod_entry`, delegating to `src/real_car_logos.cpp`.
#[link(name = "real_car_logos", kind = "static")]
unsafe extern "C" {
    fn real_car_logos_cpp_entry(
        host: *const core::ffi::c_void,
        callbacks: *mut core::ffi::c_void,
    ) -> bool;
}

#[no_mangle]
pub unsafe extern "C" fn pengvin_mod_entry(
    host: *const core::ffi::c_void,
    callbacks: *mut core::ffi::c_void,
) -> bool {
    real_car_logos_cpp_entry(host, callbacks)
}
