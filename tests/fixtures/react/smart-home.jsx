import { useState } from 'react';
import { render, loadStyleSheet, Window } from 'elate/react';
import css from './smart-home.css';
import { smartSymbols } from './smart-symbols.mjs';

loadStyleSheet(css, 'smart-home.css');
const awayCss = `:root { --ink: #E4E8F7; --muted: #B8C3DA; --accent: #B4C6FF; --line: #5B6687; --card: #272E45; --surface: #181E30; --rail: #43506B; --success: #8BD5A4; }`;

function SymbolIcon({ name, className }) {
  return <icon className={className} outline={smartSymbols[name]} />;
}

function ScenePill({ away, onClick }) {
  return <button className="pill" onClick={onClick}>{away ? '离家模式' : '居家模式'}</button>;
}

function HeaderBar({ away, onToggleScene }) {
  return <row className="header">
    <column className="heading">
      <text className="title">客厅环境控制</text>
      <text className="subtitle">3 台设备在线 · 空气优</text>
    </column>
    <column className="scene">
      <view className="pill-inset" />
      <ScenePill away={away} onClick={onToggleScene} />
    </column>
  </row>;
}

function TempSlider({ target, onTarget }) {
  const min = 16;
  const span = 10;
  return <slider trackOnly value={(target - min) / span}
    onChange={value => onTarget(Math.round((min + value * span) * 2) / 2)}
    className="temperature-slider" />;
}

function ThermostatCard({ measured, target, onTarget }) {
  const current = measured.toFixed(1);
  return <column className="card thermostat">
    <row className="device-header">
      <SymbolIcon name="thermostat" className="device-icon" />
      <text className="device-heading">恒温空调</text>
      <text className="device-subheading">{`制冷 · ${current}°C`}</text>
    </row>
    <row className="temperature-row">
      <text className="temperature">{`${current}°`}</text>
      <text className="temperature-note">{`目标 ${target}° · 湿度 48%`}</text>
    </row>
    <TempSlider target={target} onTarget={onTarget} />
  </column>;
}

function DeviceTile({ name, icon, state, detail, onToggle }) {
  return <column className="card tile" focusable>
    <row className="tile-header">
      <SymbolIcon name={icon} className={icon === "air" ? "tile-icon muted-icon" : "tile-icon"} />
      <view className="spacer" />
      <button flat className={state === 'ON' ? 'tile-toggle state-on' : 'tile-toggle'}
        onClick={onToggle}>{state}</button>
    </row>
    <text className="tile-name">{name}</text>
    <text className="tile-detail">{detail}</text>
  </column>;
}

function DeviceGrid({ light, purifier, onLight, onPurifier }) {
  return <grid className="devices">
    <DeviceTile name="主吊灯" icon="lightbulb" state={light ? 'ON' : 'OFF'} detail={light ? '亮度 75%' : '已关闭'} onToggle={onLight} />
    <DeviceTile name="新风净化" icon="air" state={purifier ? 'AUTO' : 'OFF'} detail={purifier ? 'PM2.5 · 12' : '已关闭'} onToggle={onPurifier} />
  </grid>;
}

function QuickActionRow({ away, onArm }) {
  return <column>
    <view className="quick-divider" />
    <view className="quick-inset" />
    <row className="quick">
      <text className="quick-title">{away ? '已开启离家布防' : '一键离家布防'}</text>
      <button flat className="primary" onClick={onArm}>{away ? '取消布防' : '立即执行'}</button>
    </row>
  </column>;
}

function SmartHomeScreen() {
  const measured = 22.5; // An independent sample reading, not the slider's setpoint.
  const [target, setTarget] = useState(22);
  const [light, setLight] = useState(true);
  const [purifier, setPurifier] = useState(true);
  const [away, setAway] = useState(false);
  const toggleAway = () => {
    loadStyleSheet(away ? awayCss : ':root { --ink: #1A1B23; --muted: #434655; --accent: #0037B0; --line: #C4C5D7; --card: #F3F2FE; --surface: #FFFFFF; --rail: #E2E1ED; --success: #15803D; }', 'smart-home-theme.css');
    setAway(!away);
  };
  const arm = () => {
    if (!away) {
      setLight(false);
      setPurifier(false);
    }
    toggleAway();
  };

  return <column className="screen">
    <HeaderBar away={away} onToggleScene={toggleAway} />
    <ThermostatCard measured={measured} target={target} onTarget={setTarget} />
    <DeviceGrid light={light} purifier={purifier} onLight={() => setLight(!light)} onPurifier={() => setPurifier(!purifier)} />
    <QuickActionRow away={away} onArm={arm} />
  </column>;
}

render(<Window title="SmartHomeControl" width={390} height={401}><SmartHomeScreen /></Window>);
