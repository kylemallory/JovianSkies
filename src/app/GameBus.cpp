// The ship bus in the game: topics about the player and their ship, game events, and the policy for
// flight input from apps (see docs/ship-bus.md and src/bus/Bus.h).

#include "app/GameWindow.h"

#include "core/Constants.h"
#include "core/ShipDesign.h"

#include <QJsonArray>

using namespace sj;

namespace {
double round3(double x) { return std::round(x * 1000) / 1000; }
QJsonArray arr3(const Vec3& v, double scale = 1) { return QJsonArray{round3(v.x * scale), round3(v.y * scale), round3(v.z * scale)}; }
}

bool GameWindow::sharedGame() const {
    for (const RemoteShip& r : world_.remotes) if (!r.drone) return true;
    return false;
}

void GameWindow::setupBus() {
    // Variables
    cmd_.addChoice("bus.flight_input", "Whether apps on the ship bus may fly the ship (thrust, aim, fire): solo = only when no other "
                   "human is in the game.",
                   [] { return QVector<sj::cmd::Option>{{"solo", "Solo games only"}, {"always", "Always"}, {"never", "Never"}}; },
                   [this] { return busFlight_; }, [this](const QString& v) { busFlight_ = v; if (!loadingConfig_) saveSettings(); },
                   sj::cmd::Archive);
    cmd_.addNumber("bus.tcp_port", "Also serve the ship bus on this localhost TCP port (0: off). Any local user could connect.",
                   sj::cmd::Type::Int, 0, 65535, 1, [this] { return double(busTcpPort_); },
                   [this](double v) { busTcpPort_ = int(v); if (!loadingConfig_) saveSettings(); }, sj::cmd::Archive | sj::cmd::Restart);
    cmd_.addCommand("bus.status", "", "Where the ship bus listens, and how many apps are connected.", [this](const QStringList&) {
        if (!bus_) return QString("the ship bus is off");
        QString s = QString("ship bus: %1").arg(bus_->socketPath().isEmpty() ? QString("no socket") : bus_->socketPath());
        if (bus_->tcpPort()) s += QString(", tcp 127.0.0.1:%1").arg(bus_->tcpPort());
        return s + QString(", %1 app(s) connected, flight input: %2").arg(bus_->clientCount()).arg(busFlight_);
    });
}

void GameWindow::startBus() {
    if (opt_.bus == "off") return;
    bus_ = std::make_unique<sj::bus::Bus>(cmd_);
    const QString path = opt_.bus.isEmpty() ? sj::bus::Bus::defaultSocketPath() : opt_.bus;
    if (!bus_->listen(path, quint16(busTcpPort_))) {
        qWarning("ship bus: %s", qPrintable(bus_->error()));
        bus_.reset();
        return;
    }
    if (!bus_->error().isEmpty()) qWarning("ship bus: %s", qPrintable(bus_->error()));
    qInfo("ship bus: %s%s", qPrintable(bus_->socketPath()), bus_->tcpPort() ? qPrintable(QString(" and tcp 127.0.0.1:%1").arg(bus_->tcpPort())) : "");
    bus_->setHello([this] {
        return QJsonObject{{"build", QString(SJ_BUILD_ID)}, {"pilot", QString::fromStdString(world_.localName)}, {"id", world_.localId}};
    });
    bus_->setFlightPolicy([this]() -> QString {
        if (busFlight_ == "always") return {};
        if (busFlight_ == "never") return "error: flight input from apps is off (bus.flight_input never)";
        return sharedGame() ? QString("error: flight input from apps is off in shared games (bus.flight_input)") : QString();
    });

    bus_->addTopic({"ship.state", "Position, velocity and attitude of your ship (Io-centred frame, metres and m/s).", 10, 60, [this] {
        const Ship& s = world_.ship;
        const Vec3 rel = world_.relativeVelocity(ref_);
        return QJsonObject{
            {"alive", world_.self.alive}, {"time", world_.time},
            {"id", world_.localId}, {"name", QString::fromStdString(world_.localName)}, {"origin_m", arr3(s.bodyOrigin())},
            {"pos_m", arr3(s.pos)}, {"vel_ms", arr3(s.vel)}, {"altitude_m", round3(norm(s.pos) - env::kRIo)}, {"speed_ms", round3(norm(s.vel))},
            {"ref", cmd_.var("view.ref")->get()}, {"rel_vel_ms", arr3(rel)}, {"rel_speed_ms", round3(norm(rel))},
            {"aim", arr3(s.podForward())}, {"aim_up", arr3(s.qPod.rotate({0, 1, 0}))}, {"body_forward", arr3(s.bodyForward())},
            {"q_pod", QJsonArray{s.qPod.w, s.qPod.x, s.qPod.y, s.qPod.z}}, {"q_body", QJsonArray{s.q.w, s.q.x, s.q.y, s.q.z}},
            {"burning", s.tel.burning}, {"throttle", round3(s.tel.throttle)}, {"accel_g", round3(norm(s.tel.accel) / env::kG0)},
            {"thrust_cmd", arr3(s.tel.thrustCmdWorld)}, {"gimbal_locked", gimbalLocked_}, {"view", cockpit_ ? "cockpit" : "chase"},
        };
    }});
    bus_->addTopic({"ship.systems", "Hull, propellant, heat, radiators, weapons and drive settings.", 2, 10, [this] {
        const Ship& s = world_.ship;
        return QJsonObject{
            {"hull", world_.self.health}, {"propellant_kg", round3(s.prop)}, {"propellant_max_kg", s.spec->propMax},
            {"dry", s.tel.dry}, {"heat", round3(s.heat / s.spec->heatMax)}, {"heat_j", s.heat}, {"waste_w", s.tel.waste}, {"reject_w", s.tel.reject},
            {"radiators", round3(s.radExt)}, {"radiators_deployed", radDeploy_}, {"exhaust_kms", exhaustKms_},
            {"coilgun_rounds", [&s] { QJsonArray a; for (int n : s.ammo) a << n; return a; }()}, {"ship", QString::fromStdString(s.spec->id)}, {"repeaters_firing", s.tel.firing},
            {"faction", cmd_.var("player.faction")->get()}, {"kills", world_.self.kills}, {"deaths", world_.self.deaths},
        };
    }});
    bus_->addTopic({"radar.contacts", "Every other ship within 30 km: range, bearing from your aim, closing speed, faction.", 5, 30, [this] {
        const Ship& s = world_.ship;
        const Vec3 me = s.bodyOrigin();
        QJsonArray list;
        for (const RemoteShip& r : world_.remotes) {
            if (!r.st.alive) continue;
            const Vec3 d = r.pos - me;
            const double range = norm(d);
            if (range > 30000) continue;
            const Vec3 local = s.qPod.conj().rotate(d);   // pod frame: +Z aim, +Y up, +X left
            const double az = std::atan2(-local.x, local.z) / kDeg, el = std::atan2(local.y, std::hypot(local.x, local.z)) / kDeg;
            list.append(QJsonObject{
                {"id", r.id}, {"name", QString::fromStdString(r.name)}, {"ship", QString::fromStdString(r.spec->id)}, {"faction", r.faction == kDroneFaction ? QString("drones") : QString(factionName(r.faction)).toLower()},
                {"drone", r.drone}, {"hostile", world_.hostile(r.id)}, {"hull", r.st.health}, {"range_m", round3(range)},
                {"closing_ms", round3(-dot(r.vel - s.vel, d / std::max(range, 1e-9)))}, {"bearing_deg", round3(az)}, {"elevation_deg", round3(el)},
                {"rel_pos_m", arr3(d)}, {"rel_vel_ms", arr3(r.vel - s.vel)}, {"focused", r.id == world_.focusId},
            });
        }
        return QJsonObject{{"range_m", 30000}, {"contacts", list}};
    }});
    bus_->addTopic({"resupply", "The resupply boom, the link, what has moved, and offers and asks with other pilots.", 5, 30, [this] {
        const auto items = [](const Items& q, QJsonObject o = {}) {   // each item by its bus key ("water_kg"); -1: all of it
            for (int i = 0; i < kItemCount; ++i) o[itemInfo(i).busKey] = round3(q[i]);
            return o;
        };
        const auto deal = [&](const World::PendingDeal& d) -> QJsonValue {
            if (!d.valid) return QJsonValue();
            static const char* kinds[] = {"offer", "ask", "ack", "nak", "cancel"};
            return QJsonObject{{"kind", kinds[int(d.msg.kind)]}, {"from", d.msg.from}, {"to", d.msg.to}, {"items", items(d.msg.items)},
                               {"expires_in_s", round3(d.expires - world_.time)}};
        };
        static const char* phases[] = {"free", "capture", "locked", "recover"};
        static const char* states[] = {"idle", "linking", "linked", "broken"};
        static const char* ends[] = {"none", "full", "empty", "released", "broke", "lost"};
        const BoomState& b = world_.boom;
        const FuelLink& f = world_.fuel;
        QJsonValue partnerFace;   // the partner's coupling face as we see it (world): what our link measures against
        {
            const int pid = f.active() ? f.supplier : b.partner;
            World::SupplierView v;
            if (pid >= 0 && world_.supplierView(pid, v) && v.spec && v.spec->boom.present()) partnerFace = arr3(v.portPos(v.spec->boom.port));
        }
        QJsonObject o{
            {"partner_face_m", partnerFace},
            {"face_m", world_.hasBoom() ? QJsonValue(arr3(world_.ship.pointWorld(boomFace(world_.ship.spec->boom, b.ch).p))) : QJsonValue()},
            {"face_dir", world_.hasBoom() ? QJsonValue(arr3(world_.ship.q.rotate(boomFace(world_.ship.spec->boom, b.ch).q.rotate({0, 0, 1})))) : QJsonValue()},
            {"has_boom", world_.hasBoom()}, {"boom_extended", b.extended},
            {"boom_carriage", world_.hasBoom() && world_.ship.spec->boom.carriage > 0 ? QJsonValue(round3(b.carriage)) : QJsonValue()}, {"boom_phase", phases[int(b.phase)]}, {"boom_partner", b.partner},
            {"boom_strain_m", round3(b.strain)}, {"too_close", world_.couplingTooClose()},
            {"misaligned", b.ourMisaligned}, {"partner_misaligned", b.theirMisaligned},
            {"link", states[int(f.state)]}, {"supplier", f.supplier}, {"stretch_m", round3(f.stretch)}, {"tension_n", round3(f.tension)}, {"last_end", ends[int(f.ended)]}, {"done", f.done},
            {"want", items(world_.fuelWant)},
            {"deal_in", deal(world_.dealIn)}, {"deal_out", deal(world_.dealOut)},
            {"give_to", world_.giveTo}, {"give", items(world_.giveDeal)},
            {"dialog", [&]() -> QJsonValue {   // the resupply dialog, if open: for tests and agents that work it like a player
                const ResupplyDialog& d = resupplyDialog_;
                if (!d.active()) return QJsonValue();
                QJsonObject buttons;
                for (const auto& [name, r] : d.hitAreas()) buttons[name] = QJsonArray{round3(r.x()), round3(r.y()), round3(r.width()), round3(r.height())};
                Items amounts;
                for (int i = 0; i < kItemCount; ++i) amounts[i] = d.amount(i);
                return items(amounts, QJsonObject{{"mode", d.mode() == ResupplyDialog::Mode::Incoming ? "incoming" : "compose"}, {"offer", d.offering()},
                                                  {"enter", d.enterCommand()}, {"buttons_hud_px", buttons}});
            }()},
            {"given", items(world_.given)},
        };
        return items(f.moved, o);   // what has moved over the link, at the top level
    }});
    bus_->addTopic({"nav", "Orbit around Io, the Sun and Jupiter, the drone zone and wave.", 1, 10, [this] {
        const Ship& s = world_.ship;
        const World::OrbitInfo ob = world_.orbitAbout(s.pos, s.vel);
        const double rb = norm(s.pos - world_.bodyPos(ob.body));
        const Vec3 toJ = world_.jupiterPos() - s.pos;
        QJsonArray bodies;
        for (int b = 0; b < kBodyCount; ++b) {
            const Vec3 d = world_.bodyPos(b) - s.pos;
            bodies.append(QJsonObject{{"name", QString(kBodyInfo[b].name).toLower()}, {"dir", arr3(d / norm(d))},
                                      {"range_m", round3(norm(d))}, {"altitude_m", round3(norm(d) - kBodyInfo[b].radius)},
                                      {"rel_vel_ms", arr3(s.vel - world_.bodyVel(b))}});
        }
        QJsonObject o{
            {"orbit_body", QString(kBodyInfo[ob.body].name).toLower()}, {"altitude_m", round3(ob.altitude)},
            {"ground_alt_m", round3(world_.heightAboveGround(s.pos))}, {"eccentricity", round3(ob.ecc)},
            {"periapsis_alt_m", round3(ob.periAlt)}, {"apoapsis_alt_m", ob.escaping ? QJsonValue() : QJsonValue(round3(ob.apoAlt))},
            {"escaping", ob.escaping}, {"orbital_speed_ms", round3(ob.speed)}, {"circular_speed_ms", round3(std::sqrt(kBodyInfo[ob.body].mu / rb))},
            {"bodies", bodies},
            {"sun_dir", arr3(world_.sunDir)}, {"jupiter_dir", arr3(toJ / norm(toJ))}, {"jupiter_dist_m", round3(norm(toJ))},
            {"julian_date", world_.jd()}, {"wave", world_.wave + 1}, {"drone_level", world_.droneLevel},
        };
        if (world_.zoneActive) o["zone"] = QJsonObject{{"pos_m", arr3(world_.zonePos)}, {"range_m", round3(norm(world_.zonePos - s.bodyOrigin()))}};
        o["time_warp"] = warp_;
        o["time_warp_now"] = effWarp_;
        o["propellant_kg"] = round3(s.prop);
        if (navTarget_ >= 0) {   // the navigation target and the guidance (autopilot when flying, else the flight director)
            const sj::nav::Autopilot& g = guide();
            const double burnAt = g.nextBurnAt(world_);
            QJsonObject n{{"target", QString(kBodyInfo[navTarget_].name).toLower()},
                          {"range_m", round3(norm(world_.bodyPos(navTarget_) - s.pos) - kBodyInfo[navTarget_].radius)},
                          {"speed_vs_target_ms", round3(norm(s.vel - world_.bodyVel(navTarget_)))},
                          {"autopilot", autopilot_.active()}, {"phase", sj::nav::Autopilot::phaseName(g.phase())},
                          {"status", QString::fromStdString(g.status())}, {"burning", g.burning()}, {"burn_to_go_ms", round3(g.toGain())},
                          {"next_burn_in_s", burnAt >= 0 ? QJsonValue(round3(burnAt - world_.time)) : QJsonValue()},
                          {"arrival_in_s", g.plan().ok ? QJsonValue(round3(g.arrivalTime() - world_.time)) : QJsonValue()},
                          {"plan_dv_ms", g.plan().ok ? QJsonValue(round3(g.plan().dv())) : QJsonValue()},
                          {"trip_mode", sj::nav::tripModeName(autopilot_.prefs().mode)}, {"reserve_pct", round3(autopilot_.prefs().reserve * 100)}};
            QJsonArray gates;
            for (const sj::nav::Gate& gt : g.gates(world_))
                gates.append(QJsonObject{{"name", QString::fromStdString(gt.name)}, {"ignition_in_s", round3(gt.tIgnite - world_.time)},
                                         {"cutoff_in_s", round3(gt.tCutoff - world_.time)}, {"dv_ms", round3(gt.dv)}, {"pos_m", arr3(gt.pos)},
                                         {"dir", arr3(gt.dir)}, {"burning", gt.burning}});
            n["gates"] = gates;
            o["nav_target"] = n;
        }
        return o;
    }});
}

void GameWindow::busEvent(const QJsonObject& e) {
    if (bus_) bus_->publish("events", e);
}
