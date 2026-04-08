#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ==========================================
// WIFI SETTINGS
// ==========================================
const char* ssid = "SmartEV_WPT";
const char* password = "password123";

WebServer server(80);

// ==========================================
// LCD PINS & SETTINGS
// ==========================================
const int I2C_SDA = 21;
const int I2C_SCL = 22;
LiquidCrystal_I2C lcd(0x27, 16, 2); 

// ==========================================
// MOTOR DRIVER PINS (L298N)
// ==========================================
const int ENA = 14; 
const int IN1 = 27; 
const int IN2 = 26; 

const int IN3 = 25; 
const int IN4 = 33; 
const int ENB = 32; 

int currentSpeed = 255; 

// ==========================================
// SENSOR PINS & VARIABLES
// ==========================================
const int voltagePin = 34;
const int currentPin = 35;

float rxVoltage = 0.0;
float rxCurrent = 0.0;
float rxPower = 0.0;
bool isWptConnected = false; // NEW: Strict boolean for status tracking

// Calibration variables
float voltageMultiplier = 5.0; 
float currentSensitivity = 0.185; // 5A ACS712
float currentOffset = 0.0; // Auto-calibrated in setup()

// ==========================================
// HTML DASHBOARD
// ==========================================
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no">
  <title>Smart EV Dashboard</title>
  <style>
    body { font-family: Arial; text-align: center; background-color: #1e1e1e; color: #fff; margin: 0; padding: 10px; touch-action: pan-y;}
    .card { background-color: #2c2c2c; padding: 20px; border-radius: 10px; margin: 10px auto; max-width: 400px; box-shadow: 0 4px 8px rgba(0,0,0,0.5);}
    .btn { background-color: #008CBA; border: none; color: white; padding: 15px; margin: 5px; font-size: 24px; border-radius: 10px; cursor: pointer; width: 80px; height: 80px; user-select: none; -webkit-user-select: none; touch-action: none;}
    .btn:active { background-color: #005f7a; }
    .btn-stop { background-color: #f44336; font-size: 18px; width: 80px;}
    .btn-stop:active { background-color: #da190b; }
    h2 { color: #4CAF50; margin-bottom: 5px;}
    .data-row { display: flex; justify-content: space-between; font-size: 18px; margin: 10px 0; border-bottom: 1px solid #444; padding-bottom: 5px;}
    .controls { display: grid; grid-template-columns: repeat(3, 1fr); gap: 10px; justify-items: center; align-items: center; margin-top: 10px;}
    .slider { width: 100%; margin-top: 15px; height: 25px;}
    .status-active { color: #4CAF50; font-weight: bold; }
    .status-inactive { color: #f44336; font-weight: bold; }
  </style>
</head>
<body>
  <h2>Smart EV Control</h2>
  
  <div class="card">
    <h3 style="color: #ffeb3b; margin-top: 0;">WPT Link Status</h3>
    <p>Status: <span id="wptStatus" class="status-inactive">Not Received</span></p>
    <div class="data-row"><span>Rx Voltage:</span> <span id="volt">0.00 V</span></div>
    <div class="data-row"><span>Rx Current:</span> <span id="curr">0.00 A</span></div>
    <div class="data-row"><span>Rx Power:</span> <span id="pwr">0.00 W</span></div>
  </div>

  <div class="card">
    <h3 style="margin-top: 0;">Speed Limit (100 - 255)</h3>
    <input type="range" min="100" max="255" value="255" class="slider" id="speedSlider" onchange="updateSpeed(this.value)" oninput="document.getElementById('speedVal').innerText=this.value">
    <p>Speed: <span id="speedVal">255</span></p>
  </div>

  <div class="card controls">
    <div></div>
    <button class="btn" id="btn-fwd">&#8593;</button>
    <div></div>
    
    <button class="btn" id="btn-left">&#8592;</button>
    <button class="btn btn-stop" id="btn-stop">STOP</button>
    <button class="btn" id="btn-right">&#8594;</button>
    
    <div></div>
    <button class="btn" id="btn-bwd">&#8595;</button>
    <div></div>
  </div>

<script>
  function sendCommand(cmd) { fetch('/' + cmd); }
  function updateSpeed(val) { fetch('/speed?val=' + val); }

  function bindButton(id, cmd) {
    let btn = document.getElementById(id);
    let pressEvent = function(e) { e.preventDefault(); sendCommand(cmd); };
    let releaseEvent = function(e) { e.preventDefault(); sendCommand('stop'); };
    
    btn.addEventListener('mousedown', pressEvent);
    btn.addEventListener('mouseup', releaseEvent);
    btn.addEventListener('mouseleave', releaseEvent);
    btn.addEventListener('touchstart', pressEvent, {passive: false});
    btn.addEventListener('touchend', releaseEvent, {passive: false});
  }

  bindButton('btn-fwd', 'forward');
  bindButton('btn-bwd', 'backward');
  bindButton('btn-left', 'left');
  bindButton('btn-right', 'right');
  
  document.getElementById('btn-stop').addEventListener('click', (e) => { e.preventDefault(); sendCommand('stop'); });

  setInterval(function() {
    fetch('/data')
    .then(response => response.json())
    .then(data => {
      document.getElementById('volt').innerText = data.voltage + ' V';
      document.getElementById('curr').innerText = data.current + ' A';
      document.getElementById('pwr').innerText = data.power + ' W';
      
      let statusEl = document.getElementById('wptStatus');
      
      // Checking the strict status directly from the ESP32
      if(data.status === "connected") { 
        statusEl.innerText = "Receiving Power";
        statusEl.className = "status-active";
      } else {
        statusEl.innerText = "Not Received";
        statusEl.className = "status-inactive";
      }
    });
  }, 1000);
</script>
</body>
</html>
)rawliteral";

// ==========================================
// SETUP
// ==========================================
void setup() {
  Serial.begin(115200);

  Wire.begin(I2C_SDA, I2C_SCL);
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Smart EV System");
  
  // MOTOR SETUP
  pinMode(ENA, OUTPUT);
  pinMode(ENB, OUTPUT);
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);
  stopMotors();

  // ---------------------------------------------------------
  // ABSOLUTE ZERO AUTO-CALIBRATION
  // Make sure Tx is OFF during these 2 seconds!
  // ---------------------------------------------------------
  lcd.setCursor(0, 1);
  lcd.print("Calibrating 0A..");
  
  float zeroSum = 0;
  for(int i = 0; i < 50; i++) {
    zeroSum += analogRead(currentPin);
    delay(20); 
  }
  float zeroAvg = zeroSum / 50.0;
  currentOffset = (zeroAvg / 4095.0) * 3.3; 
  // ---------------------------------------------------------

  WiFi.softAP(ssid, password);
  
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("WiFi: ");
  lcd.print(ssid);
  lcd.setCursor(0, 1);
  lcd.print("IP: 192.168.4.1");

  server.on("/", HTTP_GET, []() { server.send(200, "text/html", index_html); });
  server.on("/forward", HTTP_GET, []() { moveForward(); server.send(200, "text/plain", "OK"); });
  server.on("/backward", HTTP_GET, []() { moveBackward(); server.send(200, "text/plain", "OK"); });
  server.on("/left", HTTP_GET, []() { turnLeft(); server.send(200, "text/plain", "OK"); });
  server.on("/right", HTTP_GET, []() { turnRight(); server.send(200, "text/plain", "OK"); });
  server.on("/stop", HTTP_GET, []() { stopMotors(); server.send(200, "text/plain", "OK"); });
  
  server.on("/speed", HTTP_GET, []() { 
    if(server.hasArg("val")) {
      currentSpeed = server.arg("val").toInt();
    }
    server.send(200, "text/plain", "OK"); 
  });

  server.on("/data", HTTP_GET, []() {
    // We now send the explicit connection status to the webpage!
    String statusStr = isWptConnected ? "connected" : "disconnected";
    String json = "{\"voltage\":\"" + String(rxVoltage, 2) + 
                  "\", \"current\":\"" + String(rxCurrent, 2) + 
                  "\", \"power\":\"" + String(rxPower, 2) + 
                  "\", \"status\":\"" + statusStr + "\"}";
    server.send(200, "application/json", json);
  });

  server.begin();
}

// ==========================================
// MAIN LOOP
// ==========================================
void loop() {
  server.handleClient();
  readWPTSensors();
  updateLCD();
  delay(20); 
}

// ==========================================
// SENSOR & POWER CALCULATION
// ==========================================
void readWPTSensors() {
  // Read Voltage 
  int vRawSum = 0;
  for(int i=0; i<10; i++){
    vRawSum += analogRead(voltagePin);
    delay(2);
  }
  float vOut = ((vRawSum / 10.0) / 4095.0) * 3.3; 
  float rawVoltage = vOut * voltageMultiplier; 

  // Read Current 
  int iRawSum = 0;
  for(int i=0; i<10; i++){
    iRawSum += analogRead(currentPin);
    delay(2);
  }
  float iVolt = ((iRawSum / 10.0) / 4095.0) * 3.3;
  float rawCurrent = abs((iVolt - currentOffset) / currentSensitivity);
  
  // ---------------------------------------------------------
  // STRICT LOGIC: WE NOW USE CURRENT, NOT VOLTAGE!
  // If Current is basically 0, it is 100% disconnected.
  // ---------------------------------------------------------
  if (rawCurrent < 0.08) { // Less than 0.08A means no power is flowing.
    isWptConnected = false;
    rxVoltage = 0.00;
    rxCurrent = 0.00;
    rxPower = 0.00;
  } else {
    // Current is flowing! Coils must be touching.
    isWptConnected = true;
    rxVoltage = rawVoltage; 
    rxCurrent = rawCurrent;
    rxPower = rxVoltage * rxCurrent;
  }
}

// ==========================================
// LCD DISPLAY
// ==========================================
unsigned long lastLcdUpdate = 0;
void updateLCD() {
  if (millis() - lastLcdUpdate > 1000) { 
    lastLcdUpdate = millis();
    lcd.clear();
    
    // Check the strict boolean status flag
    if (!isWptConnected) {
      // Disconnected LCD message exactly as you requested
      lcd.setCursor(0, 0);
      lcd.print("WPT Disconnected");
      lcd.setCursor(0, 1);
      lcd.print("No Transmission ");
    } else {
      // Connected LCD data
      lcd.setCursor(0, 0);
      lcd.print("V:");
      lcd.print(rxVoltage, 1);
      lcd.print(" I:");
      lcd.print(rxCurrent, 2);
      lcd.print("A");

      lcd.setCursor(0, 1);
      lcd.print("Pwr: ");
      lcd.print(rxPower, 2);
      lcd.print(" W");
    }
  }
}

// ==========================================
// MOTOR CONTROLS
// ==========================================
void moveForward() {
  analogWrite(ENA, currentSpeed);
  analogWrite(ENB, currentSpeed);
  digitalWrite(IN1, LOW); 
  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, LOW); 
  digitalWrite(IN4, HIGH);
}

void moveBackward() {
  analogWrite(ENA, currentSpeed);
  analogWrite(ENB, currentSpeed);
  digitalWrite(IN1, HIGH); 
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH); 
  digitalWrite(IN4, LOW);
}

void turnLeft() {
  analogWrite(ENA, currentSpeed);
  analogWrite(ENB, currentSpeed);
  digitalWrite(IN1, LOW); 
  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, HIGH); 
  digitalWrite(IN4, LOW);
}

void turnRight() {
  analogWrite(ENA, currentSpeed);
  analogWrite(ENB, currentSpeed);
  digitalWrite(IN1, HIGH); 
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW); 
  digitalWrite(IN4, HIGH);
}

void stopMotors() {
  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
  digitalWrite(IN1, LOW); 
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW); 
  digitalWrite(IN4, LOW);
}
