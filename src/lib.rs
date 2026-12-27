mod exporter;

type SyncPatchesFn = unsafe extern "C" fn(
    *const u8,
    usize,
    *const u8,
    usize,
    *const u8,
    usize,
    *mut u32,
    *mut u8,
    usize,
) -> i32;

// Cargo cdylib shell: exports only `pengvin_mod_entry`, delegating to `src/real_car_logos.cpp`.
#[link(name = "real_car_logos", kind = "static")]
unsafe extern "C" {
    fn real_car_logos_cpp_entry(
        host: *const core::ffi::c_void,
        callbacks: *mut core::ffi::c_void,
        sync_fn: SyncPatchesFn,
    ) -> bool;
}

#[no_mangle]
pub unsafe extern "C" fn pengvin_mod_entry(
    host: *const core::ffi::c_void,
    callbacks: *mut core::ffi::c_void,
) -> bool {
    unsafe { real_car_logos_cpp_entry(host, callbacks, exporter::sync_patches) }
}
