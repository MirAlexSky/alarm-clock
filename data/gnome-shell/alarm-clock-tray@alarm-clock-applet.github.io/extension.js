// SPDX-License-Identifier: GPL-2.0-or-later
const {Clutter, Gio, GLib, Pango, St} = imports.gi;
const Util = imports.misc.util;
const Main = imports.ui.main;
const PopupMenu = imports.ui.popupMenu;

const INDICATOR_ID = 'alarm-clock-applet';
const BUS_NAME = 'io.github.alarm-clock-applet';
const OBJECT_PATH = '/io/github/alarm_clock_applet';
const STATUS_INTERFACE = 'io.github.alarm_clock_applet.TimerStatus';
const BUS_TIMEOUT_MS = 2000;
const PULSE_HALF_PERIOD_MS = 600;
const PULSE_MIN_OPACITY = 128;

class TrayTimerMenu {
    constructor(menu) {
        this._menu = menu;
        this._rows = new Map();
        this._refreshId = 0;
        this._request = null;
        this._section = null;
        this._openId = menu.connect('open-state-changed', (_menu, open) => {
            if (open)
                this._startRefresh();
            else
                this._stopRefresh();
        });
        this._destroyId = menu.connect('destroy', () => this.destroy());
        if (menu.isOpen)
            this._startRefresh();
    }

    destroy() {
        if (!this._menu)
            return;

        this._stopRefresh();
        this._menu.disconnect(this._openId);
        this._menu.disconnect(this._destroyId);
        this._menu = null;
        this._section?.destroy();
    }

    _startRefresh() {
        this._refresh();
        this._refreshId = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 1, () => {
            this._refresh();
            return GLib.SOURCE_CONTINUE;
        });
    }

    _stopRefresh() {
        if (this._refreshId) {
            GLib.source_remove(this._refreshId);
            this._refreshId = 0;
        }
        const request = this._request;
        this._request = null;
        request?.cancel();
    }

    _refresh() {
        if (this._request)
            return;

        const request = new Gio.Cancellable();
        this._request = request;
        Gio.DBus.session.call(BUS_NAME, OBJECT_PATH, STATUS_INTERFACE, 'GetTrayTimers', null,
            new GLib.VariantType('(sssa(uxsssb))'), Gio.DBusCallFlags.NO_AUTO_START, BUS_TIMEOUT_MS,
            request, (connection, result) => {
                let reply;
                try {
                    reply = connection.call_finish(result);
                } catch (error) {
                    if (this._request === request) {
                        this._request = null;
                        this._section?.destroy();
                        if (error.matches(Gio.DBusError, Gio.DBusError.UNKNOWN_METHOD))
                            this._stopRefresh();
                    }
                    return;
                }

                if (this._request === request) {
                    this._request = null;
                    const [title, , , timers] = reply.deep_unpack();
                    this._update(title, timers);
                }
            });
    }

    _openTimer(id, startedAt) {
        Gio.DBus.session.call(BUS_NAME, OBJECT_PATH, STATUS_INTERFACE, 'OpenTrayTimer',
            new GLib.Variant('(ux)', [id, startedAt]), null, Gio.DBusCallFlags.NO_AUTO_START,
            BUS_TIMEOUT_MS, null, (connection, result) => {
                try {
                    connection.call_finish(result);
                } catch (error) {
                    logError(error, 'Alarm Clock');
                }
            });
    }

    _createSection() {
        this._section = new PopupMenu.PopupMenuSection();
        this._section.actor.add_style_class_name('alarm-clock-tray-section');
        this._section.connect('destroy', () => {
            this._rows.clear();
            this._section = null;
            this._list = null;
            this._title = null;
            this._count = null;
        });

        const heading = new St.BoxLayout({style_class: 'alarm-clock-tray-heading'});
        this._title = new St.Label({x_expand: true});
        this._count = new St.Label({style_class: 'alarm-clock-tray-count'});
        heading.add_child(this._title);
        heading.add_child(this._count);
        this._section.box.add_child(heading);

        this._list = new PopupMenu.PopupMenuSection();
        // Like a scrollable Shell submenu, this section keeps its rows inside an St.ScrollView.
        this._list.actor = new St.ScrollView({
            style_class: 'alarm-clock-tray-list',
            hscrollbar_policy: St.PolicyType.NEVER,
            vscrollbar_policy: St.PolicyType.AUTOMATIC,
            overlay_scrollbars: true,
        });
        this._list.actor.add_actor(this._list.box);
        this._list.actor._delegate = this._list;
        this._section.addMenuItem(this._list);

        this._menu.addMenuItem(this._section, 0);
    }

    _createRow(id, startedAt) {
        const item = new PopupMenu.PopupBaseMenuItem({style_class: 'alarm-clock-tray-row'});
        item.setOrnament(PopupMenu.Ornament.HIDDEN);
        const text = new St.BoxLayout({vertical: true, x_expand: true});
        const name = new St.Label({style_class: 'alarm-clock-tray-name'});
        name.clutter_text.ellipsize = Pango.EllipsizeMode.END;
        const status = new St.Label({style_class: 'alarm-clock-tray-status'});
        const time = new St.Label({
            style_class: 'alarm-clock-tray-time',
            y_align: Clutter.ActorAlign.CENTER,
        });
        text.add_child(name);
        text.add_child(status);
        item.add_child(text);
        item.add_child(time);
        item.connect('activate', () => this._openTimer(id, startedAt));
        item.connect('key-focus-in', () => {
            item.set_accessible_name(`${name.text}, ${status.text}, ${time.text}`);
            Util.ensureActorVisibleInScrollView(this._list.actor, item);
        });
        this._list.addMenuItem(item);
        return {item, name, status, time};
    }

    _update(title, timers) {
        const focus = global.stage.get_key_focus();
        if (timers.length === 0) {
            const restoreFocus = focus && this._section?.actor.contains(focus);
            this._section?.destroy();
            if (restoreFocus && !this._menu.actor.navigate_focus(null, St.DirectionType.TAB_FORWARD, false))
                this._menu.actor.grab_key_focus();
            return;
        }

        if (!this._section)
            this._createSection();

        this._title.text = title;
        this._count.text = String(timers.length);

        const current = new Set();
        for (const [index, [id, startedAt, name, status, time, ringing]] of timers.entries()) {
            const key = `${id}:${startedAt}`;
            current.add(key);
            let row = this._rows.get(key);
            if (!row) {
                row = this._createRow(id, startedAt);
                this._rows.set(key, row);
            }
            if (row.name.text !== name || row.status.text !== status)
                row.item.set_accessible_name(`${name}, ${status}, ${time}`);
            row.name.text = name;
            row.status.text = status;
            row.time.text = time;
            if (ringing)
                row.item.add_style_class_name('alarm-clock-tray-ringing');
            else
                row.item.remove_style_class_name('alarm-clock-tray-ringing');
            if (this._list.box.get_child_at_index(index) !== row.item)
                this._list.moveMenuItem(row.item, index);
        }

        let restoreFocus = false;
        for (const [key, row] of this._rows) {
            if (!current.has(key)) {
                restoreFocus = restoreFocus || row.item === focus;
                this._rows.delete(key);
                row.item.destroy();
            }
        }
        if (restoreFocus)
            this._list.firstMenuItem.grab_key_focus();
    }
}

class AlarmClockTray {
    enable() {
        this._pulseLabel = null;
        this._settings = St.Settings.get();
        this._settingsId = this._settings.connect('notify::enable-animations', () => this._updatePulse());
        const panel = Main.panel;
        this._panelSignals = [panel._leftBox, panel._centerBox, panel._rightBox].map(box =>
            [box, box.connect('actor-added', () => this._findIndicator())]);
        this._findIndicator();
    }

    disable() {
        for (const [box, id] of this._panelSignals)
            box.disconnect(id);
        this._panelSignals = null;
        this._settings.disconnect(this._settingsId);
        this._unbindIndicator();
        this._settings = null;
    }

    _findIndicator(departing = null) {
        if (this._tray)
            return;

        // Ubuntu AppIndicators creates and updates the panel label.
        const tray = Object.values(Main.panel.statusArea).find(actor =>
            actor !== departing && actor?._indicator?.id === INDICATOR_ID);
        if (!tray)
            return;

        this._tray = tray;
        this._timerMenu = new TrayTimerMenu(tray.menu);
        this._sourceSignals = ['label', 'reset'].map(signal =>
            tray._indicator.connect(signal, () => this._syncPulse()));
        this._destroyId = tray.connect('destroy', () => {
            this._unbindIndicator();
            // During a restart the new indicator may appear before the old one is removed.
            this._findIndicator(tray);
        });
        this._syncPulse();
    }

    _unbindIndicator() {
        if (!this._tray)
            return;

        this._unbindPulseLabel();
        for (const id of this._sourceSignals)
            this._tray._indicator.disconnect(id);
        this._timerMenu.destroy();
        this._timerMenu = null;
        this._tray.disconnect(this._destroyId);
        this._tray = null;
        this._sourceSignals = null;
    }

    _syncPulse() {
        const label = this._tray?._label;
        const pulseLabel = label?.text.startsWith('+') ? label : null;
        if (pulseLabel === this._pulseLabel)
            return;

        this._unbindPulseLabel();
        if (!pulseLabel)
            return;

        this._pulseLabel = pulseLabel;
        this._labelMappedId = pulseLabel.connect('notify::mapped', () => this._updatePulse());
        this._labelDestroyId = pulseLabel.connect('destroy', () => {
            this._pulseLabel = null;
        });
        this._updatePulse();
    }

    _updatePulse() {
        const label = this._pulseLabel;
        if (!label)
            return;

        if (!label.mapped || !this._settings.enable_animations) {
            label.remove_transition('opacity');
            label.opacity = 255;
            return;
        }
        if (label.get_transition('opacity'))
            return;

        // The label owns the repeating animation, which runs while the label is visible.
        label.save_easing_state();
        label.set_easing_duration(PULSE_HALF_PERIOD_MS);
        label.set_easing_mode(Clutter.AnimationMode.EASE_IN_OUT_SINE);
        label.opacity = PULSE_MIN_OPACITY;
        label.restore_easing_state();
        label.get_transition('opacity')?.set({repeatCount: -1, autoReverse: true});
    }

    _unbindPulseLabel() {
        const label = this._pulseLabel;
        if (!label)
            return;

        this._pulseLabel = null;
        label.disconnect(this._labelMappedId);
        label.disconnect(this._labelDestroyId);
        label.remove_transition('opacity');
        label.opacity = 255;
    }
}

function init() {
    return new AlarmClockTray();
}
