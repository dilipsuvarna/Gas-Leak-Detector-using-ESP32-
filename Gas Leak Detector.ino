#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESP32Servo.h>

// ---------------- WIFI AP (NO ROUTER REQUIRED) ----------------
const char* ap_ssid = "GasDetector_AP";
const char* ap_pass = "12345678";

// ---------------- PIN MAPPING ----------------
#define GAS_PIN        34
#define SERVO_PIN      18
#define BUZZER_PIN     23
#define RED_LED_PIN    19
#define GREEN_LED_PIN  21

// ---------------- GAS THRESHOLD ----------------
int THRESHOLD_HIGH = 2200;   // Gas leak ON
int THRESHOLD_LOW  = 1800;   // Gas safe return

// ---------------- SYSTEM STATES ----------------
bool autoMode = true;        // AUTO = automatic gas response
bool alarmState = false;
int lastAvg = 0;

// ---------------- READING SMOOTHER -------------
const int SAMPLES = 12;
int buffer[SAMPLES];
int indexB = 0;
bool filled = false;

int smooth(int x){
  buffer[indexB] = x;
  indexB = (indexB + 1) % SAMPLES;
  if(indexB == 0) filled = true;

  long sum = 0;
  int count = filled ? SAMPLES : indexB;
  for(int i=0;i<count;i++) sum += buffer[i];
  return sum / count;
}

// ---------------- SERVO ----------------
Servo gate;

// ---------------- WEB SERVER -----------
WebServer server(80);


// ============================= WEB PAGE UI =============================
const char page[] PROGMEM = R"=====(
<!DOCTYPE html>
<html>
<head>
<title>ESP32 Gas Detector</title>
<style>
body{background:#0c0c0c;color:white;font-family:Arial;text-align:center;margin:0;}
h1{padding:15px;}
.container{width:90%;max-width:750px;margin:auto;}

.card{background:#1b1b1b;padding:20px;margin-top:15px;border-radius:10px;
box-shadow:0 0 12px rgba(0,255,180,.25);}

.big{font-size:26px;font-weight:bold;margin-top:6px;}
.safe{color:#00e676;}
.danger{color:#ff5252;}

.button{padding:10px 18px;border:none;color:white;border-radius:6px;
font-size:15px;margin:6px;cursor:pointer;}
.green{background:#00c851;} .red{background:#ff4444;} .blue{background:#33b5e5;}

#log{background:black;height:170px;overflow-y:auto;padding:8px;font-size:13px;border-radius:6px;}
.line{margin-bottom:4px;}
</style>
</head>
<body>
<div class='container'>

<h1> ESP32 GAS MONITORING SYSTEM </h1>

<div class='card'>
<div id='status' class='big'>Loading...</div>
Gas Value = <span id='gas'>--</span>
</div>

<div class='card'>
<b>System Mode:</b> <span id='mode'></span><br><br>
<button class='button blue' onclick='mode(1)'>AUTO MODE</button>
<button class='button blue' onclick='mode(0)'>MANUAL MODE</button>
</div>

<div class='card'>
<b>Manual Controls</b><br><br>
<button class='button green' onclick='servo(0)'>OPEN VENT</button>
<button class='button red' onclick='servo(1)'>CLOSE VENT</button><br><br>
<button class='button green' onclick='buzz(1)'>BUZZER ON</button>
<button class='button red' onclick='buzz(0)'>BUZZER OFF</button>
</div>

<div class='card'>
<b>LOGS</b>
<div id='log'></div>
</div>

</div>

<script>
function log(txt){
 let t=new Date().toLocaleTimeString();
 document.getElementById('log').innerHTML="<div class='line'>["+t+"] "+txt+"</div>"+document.getElementById('log').innerHTML;
}

function update(){
 fetch('/status').then(r=>r.json()).then(d=>{
 document.getElementById('gas').innerHTML=d.gas;
 document.getElementById('mode').innerHTML=d.auto?"AUTO":"MANUAL";

 let s=document.getElementById('status');
 if(d.state=="DANGER"){
   s.innerHTML=" GAS LEAK DETECTED ";
   s.className="big danger";
   log("⚠ Gas Leak Detected!");
 }else{
   s.innerHTML=" SAFE";
   s.className="big safe";
 }
 });
}

setInterval(update,1000);
update();

function servo(x){fetch('/servo?pos='+x);log("Servo "+(x?"OPENED":"CLOSED"));}
function buzz(x){fetch('/buzz?state='+x);log("Buzzer "+(x?"ON":"OFF"));}
function mode(x){fetch('/mode?set='+x);log("Mode changed");}
</script>
</body>
</html>
)=====";


// =========================== API HANDLERS ===========================

void sendStatus(){
  String j="{";
  j+="\"gas\":"+String(lastAvg)+",";
  j+="\"state\":\""+String(alarmState?"DANGER":"SAFE")+"\",";
  j+="\"auto\":"+String(autoMode?"true":"false");
  j+="}";
  server.send(200,"application/json",j);
}

void servoCMD(){
  bool open = server.arg("pos") == "1";
  gate.write(open?90:0);
  server.send(200,"text/plain","OK");
}

void buzzCMD(){
  bool on = server.arg("state") == "1";
  digitalWrite(BUZZER_PIN,on);
  server.send(200,"text/plain","OK");
}

void modeCMD(){
  autoMode = server.arg("set") == "1";
  server.send(200,"text/plain","OK");
}


// ============================== SETUP ==============================

void setup(){
  Serial.begin(115200);

  pinMode(BUZZER_PIN,OUTPUT);
  pinMode(RED_LED_PIN,OUTPUT);
  pinMode(GREEN_LED_PIN,OUTPUT);

  gate.attach(SERVO_PIN);
  digitalWrite(GREEN_LED_PIN,HIGH); // Start SAFE

  WiFi.softAP(ap_ssid,ap_pass);
  Serial.println("\n=== GAS DETECTION SYSTEM READY ===");
  Serial.println("WiFi SSID : GasDetector_AP");
  Serial.println("Password  : 12345678");
  Serial.println("Open: http://192.168.4.1/");
  Serial.println("=================================\n");

  server.on("/",[](){server.send_P(200,"text/html",page);});
  server.on("/status",sendStatus);
  server.on("/servo",servoCMD);
  server.on("/buzz",buzzCMD);
  server.on("/mode",modeCMD);
  server.begin();
}


// ============================== LOOP ===============================

void loop(){
  int raw = analogRead(GAS_PIN);
  lastAvg = smooth(raw);

  if(autoMode){
    if(!alarmState && lastAvg > THRESHOLD_HIGH) alarmState = true;
    if(alarmState && lastAvg < THRESHOLD_LOW) alarmState = false;

    if(alarmState){
      gate.write(90);
      digitalWrite(BUZZER_PIN,HIGH);
      digitalWrite(RED_LED_PIN,HIGH);
      digitalWrite(GREEN_LED_PIN,LOW);
    } else {
      gate.write(0);
      digitalWrite(BUZZER_PIN,LOW);
      digitalWrite(RED_LED_PIN,LOW);
      digitalWrite(GREEN_LED_PIN,HIGH);
    }
  }

  server.handleClient();
}
