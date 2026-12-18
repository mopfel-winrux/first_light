const std = @import("std");

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const os = target.result.os.tag;
    // std.Build lost its sysroot field in zig 0.17.x dev; take the macOS SDK
    // path for cross builds as an ordinary option instead (-Dsysroot=...).
    const sysroot = b.option([]const u8, "sysroot", "macOS SDK path for cross builds");

    const cflags = [_][]const u8{
        "-std=gnu11",
        "-fno-sanitize=undefined",
        "-DPLATFORM_DESKTOP",
        "-DGRAPHICS_API_OPENGL_33",
    };
    const cflags_x11 = cflags ++ [_][]const u8{"-D_GLFW_X11"};

    const raylib_sources = [_][]const u8{
        "vendor/raylib/rcore.c",
        "vendor/raylib/rshapes.c",
        "vendor/raylib/rtextures.c",
        "vendor/raylib/rtext.c",
        "vendor/raylib/rmodels.c",
        "vendor/raylib/raudio.c",
        "vendor/raylib/utils.c",
    };
    const game_sources = [_][]const u8{
        "src/main.c",
        "src/astro.c",
        "src/config.c",
        "src/catalog.c",
        "src/chart.c",
        "src/optics.c",
        "src/skymodel.c",
        "src/mount.c",
        "src/journal.c",
        "src/eyepiece.c",
        "src/sandbox.c",
        "src/game.c",
        "src/weather.c",
        "src/save.c",
        "src/ui.c",
        "src/solarsys.c",
        "src/special.c",
        "src/events.c",
        "src/incidents.c",
        "src/audio.c",
        "src/programs.c",
        "src/sketch.c",
        "src/mentor.c",
        "src/marathon.c",
    };
    const cflags_sandbox = cflags ++ [_][]const u8{"-DSTARGAZER_SANDBOX"};

    // `zig build -Ddemo=true`: the Steam demo (SPEC 14 C8) — one fixed week
    // (the 2026 Perseids new-moon window), a capped shop, demo-named exes.
    const demo = b.option(bool, "demo", "Build the Steam demo (one fixed week, capped shop)") orelse false;
    const cflags_demo = cflags ++ [_][]const u8{"-DSTARGAZER_DEMO"};
    const cflags_sandbox_demo = cflags_sandbox ++ [_][]const u8{"-DSTARGAZER_DEMO"};
    const game_flags: []const []const u8 = if (demo) &cflags_demo else &cflags;
    const sandbox_flags: []const []const u8 = if (demo) &cflags_sandbox_demo else &cflags_sandbox;

    const exe = addApp(b, if (demo) "first-light-demo" else "first-light", &game_sources, &raylib_sources, game_flags, &cflags_x11, target, optimize, os, sysroot);
    const sandbox = addApp(b, if (demo) "first-light-sandbox-demo" else "first-light-sandbox", &game_sources, &raylib_sources, sandbox_flags, &cflags_x11, target, optimize, os, sysroot);

    // Everything installs into one shippable folder: zig-out/stargazer/
    // (native and cross-built exes coexist there next to data/ and settings.cfg).
    const game_dir: std.Build.InstallDir = .{ .custom = "first-light" };
    const install_exe = b.addInstallArtifact(exe, .{ .dest_dir = .{ .override = game_dir } });
    b.getInstallStep().dependOn(&install_exe.step);
    const install_sandbox = b.addInstallArtifact(sandbox, .{ .dest_dir = .{ .override = game_dir } });
    b.getInstallStep().dependOn(&install_sandbox.step);
    const install_data = b.addInstallDirectory(.{
        .source_dir = b.path("data"),
        .install_dir = game_dir,
        .install_subdir = "data",
    });
    b.getInstallStep().dependOn(&install_data.step);
    const install_guide = b.addInstallFile(b.path("docs/PLAYING.md"), "first-light/PLAYING.md");
    b.getInstallStep().dependOn(&install_guide.step);

    const run_cmd = b.addRunArtifact(exe);
    run_cmd.setCwd(b.path("."));
    const run_step = b.step("run", "Build and run First Light (the game)");
    run_step.dependOn(&run_cmd.step);
    const run_sb = b.addRunArtifact(sandbox);
    run_sb.setCwd(b.path("."));
    const run_sb_step = b.step("run-sandbox", "Build and run the sandbox planetarium");
    run_sb_step.dependOn(&run_sb.step);

    // Headless astronomy-math test binary (no raylib).
    const test_mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        .link_libc = true,
    });
    test_mod.addCSourceFiles(.{
        .files = &.{ "src/test_astro.c", "src/astro.c", "src/skymodel.c", "src/optics.c" },
        .flags = &.{ "-std=gnu11", "-fno-sanitize=undefined" },
    });
    const test_exe = b.addExecutable(.{ .name = "test_astro", .root_module = test_mod });
    b.installArtifact(test_exe);
    const test_run = b.addRunArtifact(test_exe);
    const test_step = b.step("test-astro", "Run astronomy math checks");
    test_step.dependOn(&test_run.step);

    // Headless journal-economy test binary (no raylib).
    const jtest_mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        .link_libc = true,
    });
    jtest_mod.addCSourceFiles(.{
        .files = &.{ "src/test_journal.c", "src/journal.c", "src/astro.c", "src/optics.c" },
        .flags = &.{ "-std=gnu11", "-fno-sanitize=undefined" },
    });
    const jtest_exe = b.addExecutable(.{ .name = "test_journal", .root_module = jtest_mod });
    b.installArtifact(jtest_exe);
    const jtest_run = b.addRunArtifact(jtest_exe);
    const jtest_step = b.step("test-journal", "Run journal economy checks");
    jtest_step.dependOn(&jtest_run.step);

    // Headless economy probe (no raylib): per-gear-tier loggable counts over
    // the real visibility model (SPEC 14 A3 balance verification).
    const probe_mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        .link_libc = true,
    });
    probe_mod.addCSourceFiles(.{
        .files = &.{ "src/probe_vis.c", "src/catalog.c", "src/skymodel.c", "src/optics.c", "src/astro.c" },
        .flags = &.{ "-std=gnu11", "-fno-sanitize=undefined" },
    });
    const probe_exe = b.addExecutable(.{ .name = "probe_vis", .root_module = probe_mod });
    b.installArtifact(probe_exe);
    const probe_run = b.addRunArtifact(probe_exe);
    probe_run.setCwd(b.path("."));
    const probe_step = b.step("probe-vis", "Print loggable-object counts per gear tier");
    probe_step.dependOn(&probe_run.step);

    // Headless year-long economy simulation (no raylib). ReleaseFast: it
    // evaluates the visibility model a few hundred million times. For
    // arguments (night count, -v, -s seed, -c cfg) run the installed
    // binary from the repo root: zig-out/bin/sim_year.
    const sim_mod = b.createModule(.{
        .target = target,
        .optimize = .ReleaseFast,
        .link_libc = true,
    });
    sim_mod.addCSourceFiles(.{
        .files = &.{
            "src/sim_year.c", "src/journal.c",  "src/astro.c",
            "src/optics.c",   "src/skymodel.c", "src/weather.c",
            "src/special.c",  "src/events.c",   "src/programs.c",
            "src/catalog.c",  "src/solarsys.c", "src/save.c",
            "src/config.c",   "src/incidents.c",
        },
        .flags = &.{ "-std=gnu11", "-fno-sanitize=undefined" },
    });
    const sim_exe = b.addExecutable(.{ .name = "sim_year", .root_module = sim_mod });
    b.installArtifact(sim_exe);
    const sim_run = b.addRunArtifact(sim_exe);
    sim_run.setCwd(b.path("."));
    const sim_step = b.step("sim-year", "Run the year-long economy simulation");
    sim_step.dependOn(&sim_run.step);
}

fn addApp(
    b: *std.Build,
    name: []const u8,
    game_sources: []const []const u8,
    raylib_sources: []const []const u8,
    cflags: []const []const u8,
    cflags_x11: []const []const u8,
    target: std.Build.ResolvedTarget,
    optimize: std.builtin.OptimizeMode,
    os: std.Target.Os.Tag,
    sysroot: ?[]const u8,
) *std.Build.Step.Compile {
    const mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        .link_libc = true,
    });
    mod.addIncludePath(b.path("vendor/raylib"));
    mod.addIncludePath(b.path("vendor/raylib/external/glfw/include"));
    if (os == .linux) {
        // Vendored X11 extension headers (GLFW dlopens the libs at runtime,
        // so only headers are needed; saves requiring -dev packages).
        mod.addIncludePath(b.path("vendor/x11-headers"));
    }

    const plat_flags = if (os == .linux) cflags_x11 else cflags;
    mod.addCSourceFiles(.{ .files = game_sources, .flags = cflags });
    mod.addCSourceFiles(.{ .files = raylib_sources, .flags = plat_flags });

    switch (os) {
        .windows => {
            mod.addCSourceFiles(.{ .files = &.{"vendor/raylib/rglfw.c"}, .flags = plat_flags });
            mod.linkSystemLibrary("winmm", .{});
            mod.linkSystemLibrary("gdi32", .{});
            mod.linkSystemLibrary("opengl32", .{});
            mod.linkSystemLibrary("user32", .{});
            mod.linkSystemLibrary("shell32", .{});
        },
        .macos => {
            mod.addCSourceFiles(.{
                .files = &.{"vendor/raylib/rglfw.c"},
                .flags = plat_flags,
                .language = .objective_c,
            });
            // zig 0.17 removed b.sysroot; cross-arch macOS SDK builds now
            // pass -Dsysroot=<path> (CI builds macOS natively and skips it).
            if (sysroot) |sr| {
                mod.addFrameworkPath(.{ .cwd_relative = b.fmt("{s}/System/Library/Frameworks", .{sr}) });
                mod.addLibraryPath(.{ .cwd_relative = b.fmt("{s}/usr/lib", .{sr}) });
                mod.addSystemIncludePath(.{ .cwd_relative = b.fmt("{s}/usr/include", .{sr}) });
            }
            mod.linkFramework("Cocoa", .{});
            mod.linkFramework("IOKit", .{});
            mod.linkFramework("CoreVideo", .{});
            mod.linkFramework("OpenGL", .{});
            mod.linkFramework("CoreAudio", .{});
            mod.linkFramework("AudioToolbox", .{});
            mod.linkFramework("CoreFoundation", .{});
        },
        else => { // linux & friends
            mod.addCSourceFiles(.{ .files = &.{"vendor/raylib/rglfw.c"}, .flags = cflags_x11 });
            mod.linkSystemLibrary("X11", .{});
            mod.linkSystemLibrary("GL", .{});
            mod.linkSystemLibrary("m", .{});
            mod.linkSystemLibrary("pthread", .{});
            mod.linkSystemLibrary("dl", .{});
            mod.linkSystemLibrary("rt", .{});
        },
    }

    return b.addExecutable(.{ .name = name, .root_module = mod });
}
