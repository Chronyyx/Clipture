cmake_minimum_required(VERSION 3.24)
project(clipture_engine LANGUAGES C CXX)

# Sidecars must run on a clean Windows installation without a separate VC++
# redistributable. Apply to both the engine and its native test executable.
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# The engine vendors its dependencies. A machine-wide `vcpkg integrate install`
# would otherwise hook every Visual Studio target to copy vcpkg DLLs, trying
# pwsh.exe first and failing noisily where PowerShell 7 is not installed.
set(CMAKE_VS_GLOBALS "VCPkgLocalAppDataDisabled=true")

include(CTest)

add_library(clipture_selection_trace STATIC src/FrameSelectionTrace.cpp)
target_include_directories(clipture_selection_trace PUBLIC include)
target_compile_features(clipture_selection_trace PUBLIC cxx_std_20)
target_compile_definitions(clipture_selection_trace PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

add_library(clipture_json_fields STATIC src/protocol/JsonFields.cpp)
target_include_directories(clipture_json_fields PUBLIC include)
target_compile_features(clipture_json_fields PUBLIC cxx_std_20)

add_compile_definitions(_CRT_SECURE_NO_WARNINGS)

# RNNoise as upstream builds it: the int8 network (DISABLE_DEBUG_FLOAT; the
# float copy of the weights is a training/debug aid) with SSE4.1 or AVX2
# kernels picked at run time (CPUID; MSVC defines no __SSE2__ on x64). The
# float build streamed 11 MB of weights per 10 ms frame: about 1 ms of a Pro
# Audio priority thread for every 10 ms of microphone.
add_library(clipture_rnnoise STATIC
  third_party/rnnoise/src/celt_lpc.c
  third_party/rnnoise/src/denoise.c
  third_party/rnnoise/src/kiss_fft.c
  third_party/rnnoise/src/pitch.c
  third_party/rnnoise/src/rnn.c
  third_party/rnnoise/src/nnet.c
  third_party/rnnoise/src/nnet_default.c
  third_party/rnnoise/src/parse_lpcnet_weights.c
  third_party/rnnoise/src/rnnoise_tables.c
  third_party/rnnoise/src/rnnoise_data.c
  third_party/rnnoise/src/x86/x86cpu.c
  third_party/rnnoise/src/x86/x86_dnn_map.c
  third_party/rnnoise/src/x86/nnet_sse4_1.c
  third_party/rnnoise/src/x86/nnet_avx2.c
)
target_include_directories(clipture_rnnoise PUBLIC third_party/rnnoise/include PRIVATE third_party/rnnoise/src)
if(MSVC)
  target_compile_definitions(clipture_rnnoise PRIVATE
    DISABLE_DEBUG_FLOAT RNN_ENABLE_X86_RTCD OPUS_X86_MAY_HAVE_SSE OPUS_X86_MAY_HAVE_SSE2
    __SSE__ __SSE2__)
  target_compile_options(clipture_rnnoise PRIVATE /W3)
  set_property(SOURCE third_party/rnnoise/src/x86/nnet_sse4_1.c APPEND PROPERTY
    COMPILE_DEFINITIONS __SSSE3__ __SSE4_1__)
  set_property(SOURCE third_party/rnnoise/src/x86/nnet_avx2.c APPEND PROPERTY
    COMPILE_DEFINITIONS __SSSE3__ __SSE4_1__ __FMA__)
  set_property(SOURCE third_party/rnnoise/src/x86/nnet_avx2.c APPEND PROPERTY
    COMPILE_OPTIONS /arch:AVX2)
endif()

add_executable(clipture_engine
  src/main.cpp
  src/AacEncoderSession.cpp
  src/AudioCaptureWorker.cpp
  src/AudioMicrophoneCapture.cpp
  src/MicMonitor.cpp
  src/AudioProcessLoopbackCapture.cpp
  src/AudioSystemLoopbackCapture.cpp
  src/AudioReplayCoordinator.cpp
  src/AudioSessionWatcher.cpp
  src/CaptureBackend.cpp
  src/CaptureSession.cpp
  src/DesktopDuplicationBackend.cpp
  src/DesktopFramePreparation.cpp
  src/DesktopPointerCompositor.cpp
  src/DesktopPointerShape.cpp
  src/Diagnostics.cpp
  src/EncoderWorker.cpp
  src/NvencRateControl.cpp
  src/Engine.cpp
  src/FrameQueue.cpp
  src/GpuFrameHandoff.cpp
  src/SharedTextureReader.cpp
  src/EncoderSourceSnapshot.cpp
  src/H264PacketAnalyzer.cpp
  src/Mp4Muxer.cpp
  src/NativeRuntime.cpp
  src/ReplaySegmentStore.cpp
  src/replay/Mp4SamplePacker.cpp
  src/replay/PayloadLayoutPlan.cpp
  src/replay/CopyPayloadWriter.cpp
  src/replay/PayloadCloneJob.cpp
  src/platform/windows/CloneFileInfo.cpp
  src/platform/windows/SealedPayloadFile.cpp
  src/platform/windows/WindowsPayloadOutput.cpp
  src/mux/PreparedVideoLayout.cpp
  src/mux/InPlaceMp4Header.cpp
  src/replay/InPlaceMediaBuffer.cpp
  src/replay/InPlacePacketArchive.cpp
  src/replay/ConsumedWindow.cpp
  src/platform/windows/InPlaceFile.cpp
  src/platform/windows/ProcessElevation.cpp
  src/platform/windows/GpuSchedulingPriority.cpp
  src/platform/windows/GpuAdapterFacts.cpp
  src/GpuPriorityControl.cpp
  src/GpuPriorityMemory.cpp
  src/InstalledGames.cpp
  src/platform/windows/WindowsGameList.cpp
  src/platform/windows/MonitorIdentity.cpp
  src/ClipContentCheck.cpp
  src/platform/windows/AdminHotkeyRelay.cpp
  src/RawInputHotkey.cpp
  src/Tonemapper.cpp
  src/GameFrameProbe.cpp
  src/GameWindowCoverage.cpp
  src/OverlayCompositor.cpp
  src/OverlayWindowCapture.cpp
  src/BackendWait.cpp
  src/DisplayChangeWatcher.cpp
  src/WgcCaptureBackend.cpp
  src/WgcFramePreparation.cpp
)


target_include_directories(clipture_engine PRIVATE include ../third_party/nv-codec-headers/include)
target_compile_features(clipture_engine PRIVATE cxx_std_20)
target_compile_definitions(clipture_engine PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

if(MSVC)
  # /MP8: compile the engine's sources side by side. Capped, because an
  # uncapped parallel build has frozen a development machine before.
  target_compile_options(clipture_engine PRIVATE /W4 /permissive- /MP8)
endif()

target_link_libraries(clipture_engine PRIVATE clipture_rnnoise clipture_selection_trace clipture_json_fields dxgi d3d11 d3dcompiler windowsapp runtimeobject pdh ole32 oleaut32 taskschd shell32 avrt mfplat mfreadwrite mfuuid winmm user32 dwmapi bcrypt)

if(BUILD_TESTING)
  add_executable(clipture_selection_trace_tests tests/FrameSelectionTraceTests.cpp)
  target_link_libraries(clipture_selection_trace_tests PRIVATE clipture_selection_trace)
  add_test(NAME clipture_selection_trace COMMAND clipture_selection_trace_tests)
  add_executable(clipture_rate_control_tests tests/NvencRateControlTests.cpp src/NvencRateControl.cpp)
  target_include_directories(clipture_rate_control_tests PRIVATE include ../third_party/nv-codec-headers/include)
  target_compile_features(clipture_rate_control_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_rate_control COMMAND clipture_rate_control_tests)
  add_executable(clipture_encoded_frontier_tests tests/EncodedFrontierTests.cpp)
  target_include_directories(clipture_encoded_frontier_tests PRIVATE include)
  target_compile_features(clipture_encoded_frontier_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_encoded_frontier COMMAND clipture_encoded_frontier_tests)
  add_executable(clipture_gpu_starvation_tests tests/GpuStarvationDetectorTests.cpp)
  target_include_directories(clipture_gpu_starvation_tests PRIVATE include)
  target_compile_features(clipture_gpu_starvation_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_gpu_starvation COMMAND clipture_gpu_starvation_tests)
  add_executable(clipture_gpu_raise_policy_tests tests/GpuRaisePolicyTests.cpp)
  target_include_directories(clipture_gpu_raise_policy_tests PRIVATE include)
  target_compile_features(clipture_gpu_raise_policy_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_gpu_raise_policy COMMAND clipture_gpu_raise_policy_tests)
  add_executable(clipture_game_frame_probe_tests tests/GameFrameProbeTests.cpp src/GameFrameProbe.cpp)
  target_compile_features(clipture_game_frame_probe_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_game_frame_probe COMMAND clipture_game_frame_probe_tests)
  add_executable(clipture_clip_content_check_tests tests/ClipContentCheckTests.cpp src/ClipContentCheck.cpp)
  target_include_directories(clipture_clip_content_check_tests PRIVATE include)
  target_compile_features(clipture_clip_content_check_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_clip_content_check COMMAND clipture_clip_content_check_tests)
  add_executable(clipture_rnnoise_kernel_tests tests/audio/RnnoiseKernelTests.cpp)
  target_link_libraries(clipture_rnnoise_kernel_tests PRIVATE clipture_rnnoise)
  target_include_directories(clipture_rnnoise_kernel_tests PRIVATE third_party/rnnoise/src)
  target_compile_definitions(clipture_rnnoise_kernel_tests PRIVATE DISABLE_DEBUG_FLOAT RNN_ENABLE_X86_RTCD)
  target_compile_features(clipture_rnnoise_kernel_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_rnnoise_kernel COMMAND clipture_rnnoise_kernel_tests)
  add_executable(clipture_gpu_priority_memory_tests tests/GpuPriorityMemoryTests.cpp src/GpuPriorityMemory.cpp)
  target_include_directories(clipture_gpu_priority_memory_tests PRIVATE include)
  target_compile_features(clipture_gpu_priority_memory_tests PRIVATE cxx_std_20)
  target_link_libraries(clipture_gpu_priority_memory_tests PRIVATE bcrypt)
  add_test(NAME clipture_gpu_priority_memory COMMAND clipture_gpu_priority_memory_tests)
  add_executable(clipture_installed_games_tests tests/InstalledGamesTests.cpp src/InstalledGames.cpp
    src/platform/windows/WindowsGameList.cpp)
  target_include_directories(clipture_installed_games_tests PRIVATE include)
  target_compile_features(clipture_installed_games_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_installed_games COMMAND clipture_installed_games_tests)
  add_executable(clipture_json_fields_tests tests/JsonFieldsTests.cpp)
  target_link_libraries(clipture_json_fields_tests PRIVATE clipture_json_fields)
  add_test(NAME clipture_json_fields COMMAND clipture_json_fields_tests)
  add_executable(clipture_fresh_conversion_tests tests/FreshConversionTests.cpp)
  target_include_directories(clipture_fresh_conversion_tests PRIVATE include src)
  target_compile_features(clipture_fresh_conversion_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_fresh_conversion_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_fresh_conversion_tests PRIVATE d3d11 dxgi)
  add_test(NAME clipture_fresh_conversion_policy COMMAND clipture_fresh_conversion_tests)
  add_test(NAME clipture_fresh_conversion_pixels COMMAND clipture_fresh_conversion_tests --gpu)
  set_tests_properties(clipture_fresh_conversion_pixels PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
  add_executable(clipture_source_snapshot_tests tests/EncoderSourceSnapshotTests.cpp
    src/EncoderSourceSnapshot.cpp src/SharedTextureReader.cpp)
  target_include_directories(clipture_source_snapshot_tests PRIVATE src include)
  target_compile_features(clipture_source_snapshot_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_source_snapshot_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_source_snapshot_tests PRIVATE d3d11 dxgi)
  add_test(NAME clipture_encoder_source_snapshot COMMAND clipture_source_snapshot_tests)
  set_tests_properties(clipture_encoder_source_snapshot PROPERTIES TIMEOUT 20)
  add_executable(clipture_source_timestamp_tests tests/SourceTimestampGateTests.cpp)
  target_include_directories(clipture_source_timestamp_tests PRIVATE include)
  target_compile_features(clipture_source_timestamp_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_source_timestamp COMMAND clipture_source_timestamp_tests)
  add_executable(clipture_capture_stall_watch_tests tests/CaptureStallWatchTests.cpp)
  target_include_directories(clipture_capture_stall_watch_tests PRIVATE include)
  target_compile_features(clipture_capture_stall_watch_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_capture_stall_watch COMMAND clipture_capture_stall_watch_tests)
  add_executable(clipture_mic_limiter_tests tests/audio/MicLimiterTests.cpp)
  target_include_directories(clipture_mic_limiter_tests PRIVATE include)
  target_compile_features(clipture_mic_limiter_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_mic_limiter COMMAND clipture_mic_limiter_tests)
  add_executable(clipture_mic_loudness_tests tests/audio/MicLoudnessTests.cpp)
  target_include_directories(clipture_mic_loudness_tests PRIVATE include)
  target_compile_features(clipture_mic_loudness_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_mic_loudness COMMAND clipture_mic_loudness_tests)
  add_executable(clipture_mic_monitor_levels_tests tests/audio/MicMonitorLevelsTests.cpp)
  target_include_directories(clipture_mic_monitor_levels_tests PRIVATE include)
  target_compile_features(clipture_mic_monitor_levels_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_mic_monitor_levels COMMAND clipture_mic_monitor_levels_tests)
  add_executable(clipture_isolation_loud_bypass_tests tests/audio/IsolationLoudBypassTests.cpp)
  target_include_directories(clipture_isolation_loud_bypass_tests PRIVATE include)
  target_compile_features(clipture_isolation_loud_bypass_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_isolation_loud_bypass COMMAND clipture_isolation_loud_bypass_tests)
  add_executable(clipture_tone_curve_tests tests/ToneCurveControlTests.cpp)
  target_include_directories(clipture_tone_curve_tests PRIVATE include)
  target_compile_features(clipture_tone_curve_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_tone_curve COMMAND clipture_tone_curve_tests)
  add_executable(clipture_admin_relay_tests tests/AdminHotkeyRelayProtocolTests.cpp)
  target_include_directories(clipture_admin_relay_tests PRIVATE include)
  target_compile_features(clipture_admin_relay_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_admin_relay_protocol COMMAND clipture_admin_relay_tests)
  add_executable(clipture_shared_reader_tests tests/SharedTextureReaderTests.cpp
    src/SharedTextureReader.cpp src/CaptureBackend.cpp src/DisplayChangeWatcher.cpp src/FrameQueue.cpp
    src/platform/windows/MonitorIdentity.cpp)
  target_include_directories(clipture_shared_reader_tests PRIVATE src include)
  target_compile_features(clipture_shared_reader_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_shared_reader_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_shared_reader_tests PRIVATE clipture_selection_trace d3d11 dxgi user32)
  add_test(NAME clipture_shared_texture_reader COMMAND clipture_shared_reader_tests)
  set_tests_properties(clipture_shared_texture_reader PROPERTIES TIMEOUT 20)
  add_executable(clipture_gpu_probe_tests tests/GpuStageProbeTests.cpp)
  target_include_directories(clipture_gpu_probe_tests PRIVATE src include)
  target_compile_features(clipture_gpu_probe_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_gpu_probe_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_gpu_probe_tests PRIVATE d3d11)
  add_test(NAME clipture_gpu_probe_enabled COMMAND clipture_gpu_probe_tests)
  set_tests_properties(clipture_gpu_probe_enabled PROPERTIES ENVIRONMENT "CLIPTURE_PIPELINE_TRACE=1" TIMEOUT 15)
  add_test(NAME clipture_gpu_probe_disabled COMMAND clipture_gpu_probe_tests)
  set_tests_properties(clipture_gpu_probe_disabled PROPERTIES ENVIRONMENT "CLIPTURE_PIPELINE_TRACE=0" TIMEOUT 15)
  add_executable(clipture_gpu_handoff_tests tests/GpuFrameHandoffTests.cpp src/GpuFrameHandoff.cpp)
  target_include_directories(clipture_gpu_handoff_tests PRIVATE src include)
  target_compile_features(clipture_gpu_handoff_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_gpu_handoff_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_gpu_handoff_tests PRIVATE d3d11 dxgi)
  add_test(NAME clipture_gpu_frame_handoff COMMAND clipture_gpu_handoff_tests)
  set_tests_properties(clipture_gpu_frame_handoff PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
  add_executable(clipture_preparation_gpu_tests
    tests/DesktopPreparationGpuTests.cpp
    src/DesktopFramePreparation.cpp src/WgcFramePreparation.cpp src/OverlayCompositor.cpp src/DesktopPointerCompositor.cpp
    src/DesktopPointerShape.cpp src/Tonemapper.cpp src/CaptureBackend.cpp src/DisplayChangeWatcher.cpp src/FrameQueue.cpp
    src/platform/windows/MonitorIdentity.cpp)
  target_include_directories(clipture_preparation_gpu_tests PRIVATE include src)
  target_compile_features(clipture_preparation_gpu_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_preparation_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_preparation_gpu_tests PRIVATE clipture_selection_trace d3d11 dxgi d3dcompiler user32)
  add_test(NAME clipture_desktop_preparation_pixels COMMAND clipture_preparation_gpu_tests)
  add_test(NAME clipture_shared_hdr_pixels COMMAND clipture_preparation_gpu_tests --shared)
  add_executable(clipture_preparation_tests tests/DeferredFramePreparationTests.cpp)
  target_include_directories(clipture_preparation_tests PRIVATE include)
  target_compile_features(clipture_preparation_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_deferred_preparation COMMAND clipture_preparation_tests)
  add_executable(clipture_cadence_tests tests/EncoderCadenceTests.cpp)
  add_executable(clipture_catch_up_tests tests/CatchUpSelectionTests.cpp src/FrameQueue.cpp)
  target_include_directories(clipture_catch_up_tests PRIVATE include)
  target_compile_features(clipture_catch_up_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_catch_up_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_catch_up_tests PRIVATE clipture_selection_trace)
  add_test(NAME clipture_catch_up_selection COMMAND clipture_catch_up_tests)
  target_include_directories(clipture_cadence_tests PRIVATE include)
  target_compile_features(clipture_cadence_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_encoder_cadence COMMAND clipture_cadence_tests)
  add_executable(clipture_pcm_block_mixer_tests tests/audio/PcmBlockMixerTests.cpp)
  target_include_directories(clipture_pcm_block_mixer_tests PRIVATE include)
  target_compile_features(clipture_pcm_block_mixer_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_pcm_block_mixer COMMAND clipture_pcm_block_mixer_tests)
  add_executable(clipture_loopback_silence_tests tests/audio/LoopbackSilenceTests.cpp)
  target_include_directories(clipture_loopback_silence_tests PRIVATE include)
  target_compile_features(clipture_loopback_silence_tests PRIVATE cxx_std_20)
  add_test(NAME clipture_loopback_silence COMMAND clipture_loopback_silence_tests)
  add_executable(clipture_audio_session_watcher_tests tests/audio/AudioSessionWatcherTests.cpp src/AudioSessionWatcher.cpp)
  target_include_directories(clipture_audio_session_watcher_tests PRIVATE include)
  target_compile_features(clipture_audio_session_watcher_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_audio_session_watcher_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_audio_session_watcher_tests PRIVATE ole32)
  add_test(NAME clipture_audio_session_watcher COMMAND clipture_audio_session_watcher_tests)
  add_executable(clipture_process_list_tests tests/ProcessListTests.cpp)
  target_include_directories(clipture_process_list_tests PRIVATE include)
  target_compile_features(clipture_process_list_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_process_list_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  add_test(NAME clipture_process_list COMMAND clipture_process_list_tests)
  add_executable(clipture_packets_in_flight_tests tests/PacketsInFlightSamplerTests.cpp
    src/platform/windows/GpuAdapterFacts.cpp)
  target_include_directories(clipture_packets_in_flight_tests PRIVATE include)
  target_compile_features(clipture_packets_in_flight_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_packets_in_flight_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_packets_in_flight_tests PRIVATE dxgi pdh)
  add_executable(clipture_process_gpu_time_tests tests/ProcessGpuTimeTests.cpp
    src/platform/windows/GpuAdapterFacts.cpp)
  target_include_directories(clipture_process_gpu_time_tests PRIVATE include)
  target_compile_features(clipture_process_gpu_time_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_process_gpu_time_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_process_gpu_time_tests PRIVATE d3d11 dxgi pdh)
  add_test(NAME clipture_process_gpu_time COMMAND clipture_process_gpu_time_tests)
  add_test(NAME clipture_packets_in_flight COMMAND clipture_packets_in_flight_tests)
  set_tests_properties(clipture_packets_in_flight PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
  add_executable(clipture_packet_tests
    tests/PacketArchitectureTests.cpp
    tests/audio/AudioMixerIntegrationTests.cpp
    src/AacEncoderSession.cpp
    src/AudioReplayCoordinator.cpp
    src/DesktopPointerShape.cpp
    src/H264PacketAnalyzer.cpp
    src/FrameQueue.cpp
    src/Mp4Muxer.cpp
    src/ReplaySegmentStore.cpp
    src/replay/Mp4SamplePacker.cpp
    src/replay/PayloadLayoutPlan.cpp
    src/mux/PreparedVideoLayout.cpp
    src/mux/InPlaceMp4Header.cpp
    src/replay/InPlaceMediaBuffer.cpp
    src/replay/InPlacePacketArchive.cpp
    src/replay/ConsumedWindow.cpp
    src/platform/windows/InPlaceFile.cpp
  )
  target_include_directories(clipture_packet_tests PRIVATE include)
  target_compile_features(clipture_packet_tests PRIVATE cxx_std_20)
  target_compile_definitions(clipture_packet_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_packet_tests PRIVATE clipture_selection_trace ole32 mfplat mfreadwrite mfuuid winmm)
  if(MSVC)
    target_compile_options(clipture_packet_tests PRIVATE /W4 /permissive-)
  endif()
  add_test(NAME clipture_packet_architecture COMMAND clipture_packet_tests)
  add_subdirectory(tests/replay)

  # Synthetic capture workload for frame-stability trials; never staged or shipped.
  # Audio replay CPU bench (tools/audio-load-bench); never staged or shipped.
  add_executable(clipture_audio_load_bench
    tools/audio-load-bench/main.cpp
    src/AacEncoderSession.cpp
    src/AudioReplayCoordinator.cpp
    src/ReplaySegmentStore.cpp
    src/H264PacketAnalyzer.cpp
    src/Mp4Muxer.cpp
    src/replay/Mp4SamplePacker.cpp
    src/replay/PayloadLayoutPlan.cpp
    src/mux/PreparedVideoLayout.cpp
    src/mux/InPlaceMp4Header.cpp
    src/replay/InPlaceMediaBuffer.cpp
    src/replay/InPlacePacketArchive.cpp
    src/replay/ConsumedWindow.cpp
    src/platform/windows/InPlaceFile.cpp
  )
  target_include_directories(clipture_audio_load_bench PRIVATE include)
  target_compile_features(clipture_audio_load_bench PRIVATE cxx_std_20)
  target_compile_definitions(clipture_audio_load_bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_audio_load_bench PRIVATE clipture_selection_trace ole32 mfplat mfreadwrite mfuuid winmm)

  # Bare WGC session (tools/capture-floor): the cost of capture itself.
  add_executable(clipture_capture_floor tools/capture-floor/main.cpp)
  target_compile_features(clipture_capture_floor PRIVATE cxx_std_20)
  target_compile_definitions(clipture_capture_floor PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_capture_floor PRIVATE d3d11 dxgi windowsapp)

  add_executable(clipture_stress_window
    tools/stress-window/main.cpp
    tools/stress-window/StressRenderer.cpp
    tools/stress-window/StressTimeline.cpp)
  target_compile_features(clipture_stress_window PRIVATE cxx_std_20)
  target_compile_definitions(clipture_stress_window PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(clipture_stress_window PRIVATE d3d11 dxgi d3dcompiler user32 winmm avrt)
  if(MSVC)
    target_compile_options(clipture_stress_window PRIVATE /W4 /permissive-)
  endif()
endif()
