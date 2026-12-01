use super::{
    client::Client,
    pending::Pending,
    wire::{self, Message, PROTOCOL_VERSION},
};
use std::{sync::Arc, thread};
use tauri::{ipc::InvokeBody, Manager, WebviewUrl, WebviewWindowBuilder, WindowEvent};
#[cfg(debug_assertions)]
use tauri::Listener;

pub fn run() -> Result<(), Box<dyn std::error::Error>> {
    // This role is entered before the single-instance plugin or AppState setup.
    // Its only bootstrap channel is the private stdin pipe inherited at spawn.
    let frame = wire::read_frame(&mut std::io::stdin())?.ok_or("Missing private UI bootstrap")?;
    let Message::Bootstrap {
        version,
        webview_directory,
        sounds_directory,
        smoke,
    } = frame.message
    else {
        return Err("Invalid UI bootstrap message".into());
    };
    if version != PROTOCOL_VERSION
        || !webview_directory.is_absolute()
        || !sounds_directory.is_absolute()
    {
        return Err("Unsupported UI bootstrap version or paths".into());
    }
    let client = Arc::new(Client {
        output: super::output::start(std::io::stdout()),
        pending: Arc::new(Pending::default()),
    });
    let invoke_client = client.clone();
    let setup_client = client.clone();
    let close_client = client.clone();
    let clip_audio = super::clip_audio::Player::new(client.clone());
    let page_audio = clip_audio.clone();
    let builder = super::worker_media::register(tauri::Builder::default(), client.clone());
    let application = builder
        .invoke_handler(move |invoke| {
            let command = invoke.message.command().to_owned();
            let InvokeBody::Json(args) = invoke.message.payload() else {
                invoke
                    .resolver
                    .reject("Only JSON host commands are accepted");
                return true;
            };
            let args = args.clone();
            if let Some(action) = command.strip_prefix(super::clip_audio::PREFIX) {
                let action = action.to_owned();
                let player = clip_audio.clone();
                tauri::async_runtime::spawn(async move {
                    match super::clip_audio::invoke(&player, &action, args).await {
                        Ok(value) => invoke.resolver.resolve(value),
                        Err(error) => invoke.resolver.reject(error),
                    }
                });
                return true;
            }
            let client = invoke_client.clone();
            let settings_window = invoke.message.webview().window();
            let is_settings = command == "get_settings" || command == "save_settings";
            tauri::async_runtime::spawn(async move {
                match client.invoke(command, args).await {
                    Ok(value) => {
                        if is_settings {
                            if let Ok(settings) = serde_json::from_value(value.clone()) {
                                if let Some(window) =
                                    settings_window.app_handle().get_webview_window("main")
                                {
                                    crate::app::window_appearance::apply(&window, &settings);
                                }
                            }
                        }
                        invoke.resolver.resolve(value)
                    }
                    Err(error) => invoke.resolver.reject(error),
                }
            });
            true
        })
        .setup(move |application| {
            application
                .asset_protocol_scope()
                .allow_directory(&sounds_directory, false)?;
            let handle = application.handle().clone();
            let reader_client = setup_client.clone();
            thread::spawn(move || super::client::read(handle, reader_client));
            #[cfg(debug_assertions)]
            if smoke {
                let output = setup_client.output.clone();
                application.listen("clipture-smoke-result", move |event| {
                    if let Ok(report) = serde_json::from_str(event.payload()) {
                        let _ = output.try_send(Message::SmokeReport { report }.into());
                    }
                });
            }
            setup_client.output.send(
                Message::Ready {
                    version: PROTOCOL_VERSION,
                }
                .into(),
            )?;
            let window = WebviewWindowBuilder::new(
                application,
                "main",
                WebviewUrl::App("index.html".into()),
            )
            .title("Clipture")
            .visible(false)
            // Aero clears its background so the desktop shows round its shell;
            // every other theme paints the window opaque.
            .transparent(true)
            .background_color(tauri::webview::Color(17, 17, 16, 255))
            .inner_size(1240.0, 780.0)
            .min_inner_size(980.0, 640.0)
            .data_directory(webview_directory.clone())
            .on_page_load(move |window, payload| {
                // A reloaded page has forgotten the clip it was playing.
                if payload.event() == tauri::webview::PageLoadEvent::Started {
                    page_audio.close();
                }
                #[cfg(debug_assertions)]
                if smoke && payload.event() == tauri::webview::PageLoadEvent::Finished {
                    let _ = window.eval(include_str!("../smoke.js"));
                }
                #[cfg(not(debug_assertions))]
                let _ = (window, payload, smoke);
            })
            .build()?;
            crate::app::window_appearance::watch(&window);
            super::worker_health::watch(&window);
            Ok(())
        })
        .on_window_event(move |window, event| {
            if let WindowEvent::CloseRequested { api, .. } = event {
                api.prevent_close();
                // Delivered even when media replies fill the queue, so the
                // controller never mistakes a user's close for a crash.
                let _ = close_client.output.signal(Message::Closing {}.into());
                close_window(window.app_handle());
            }
        })
        .build(tauri::generate_context!())?;
    application.run(move |_app, event| {
        if matches!(event, tauri::RunEvent::Exit) {
            client.pending.close("UI closed");
        }
    });
    Ok(())
}

pub fn close_window(app: &tauri::AppHandle) {
    #[cfg(windows)]
    if let Some(window) = app.get_webview_window("main") {
        let closing = app.clone();
        if window
            .with_webview(move |webview| {
                let _ = unsafe { webview.controller().Close() };
                closing.exit(0);
            })
            .is_ok()
        {
            return;
        }
    }
    app.exit(0);
}
