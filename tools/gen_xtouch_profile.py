import json
C=[]
def layer(name,enc_cc,push,btn,fader):
    for i in range(8):
        C.append({"id":f"enc{i+1}_turn","label":f"Encoder {i+1} (giro)","type":"encoder","layer":name,
          "input":{"msg":"cc","number":enc_cc+i},"ring":{"msg":"cc","number":enc_cc+i,"range":[0,127]}})
        C.append({"id":f"enc{i+1}_push","label":f"Encoder {i+1} (pulsar)","type":"button","layer":name,
          "input":{"msg":"note","number":push+i}})
    for i in range(16):
        C.append({"id":f"button_{i+1}","label":f"Botón {i+1}","type":"button","layer":name,
          "input":{"msg":"note","number":btn+i},"led":{"msg":"note","number":btn+i,"states":{"off":0,"on":1,"blink":2}}})
    C.append({"id":"fader","label":"Fader","type":"fader","layer":name,"input":{"msg":"cc","number":fader}})
layer("A",1,0,8,9)
layer("B",11,24,32,10)
p={"id":"behringer-x-touch-mini","name":"BEHRINGER X-TOUCH MINI","match":["X-TOUCH MINI"],
"setup_hint":"Usar modo Standard (no MC).","default_channel":11,"layers":["A","B"],"controls":C}
json.dump(p,open("data/data/devices/behringer-x-touch-mini.json","w"),indent=1,ensure_ascii=False)
