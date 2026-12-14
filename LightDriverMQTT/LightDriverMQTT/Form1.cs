using HiveMQtt.Client;
using HiveMQtt.Client.Events;
using HiveMQtt.Client.Results;
using HiveMQtt.MQTT5.ReasonCodes;
using System.Diagnostics.Metrics;
using System.Net;
using System.Security;
using System.Text;

namespace LightDriverMQTT
{

    public partial class Form1 : Form
    {
        ushort LED_00_1 = 0b0000000000000000;
        ushort LED_01_1 = 0b1000000000000000;
        ushort LED_02_1 = 0b0100000000000000;
        ushort LED_03_1 = 0b0010000000000000;
        ushort LED_04_1 = 0b0001000000000000;
        ushort LED_05_1 = 0b0000100000000000;
        ushort LED_06_1 = 0b0000010000000000;
        ushort LED_07_1 = 0b0000001000000000;
        ushort LED_08_1 = 0b0000000100000000;
        ushort LED_09_1 = 0b0000000000000001;
        ushort LED_10_1 = 0b0000000000000010;
        ushort LED_11_1 = 0b0000000000000100;
        ushort LED_12_1 = 0b0000000000001000;
        ushort LED_13_1 = 0b0000000000010000;
        ushort LED_14_1 = 0b0000000000100000;
        ushort LED_15_1 = 0b0000000001000000;
        ushort LED_16_1 = 0b0000000010000000;

        UInt16[] messageVal = { 0x0000, 0x0000, 0xFFFF };

        int frameDelay = 100;

        int counter = 0;
        HiveMQClient? client;
        bool isConnected;

        // reconnect after an unexpected disconnect - waits between attempts, last value repeats
        static readonly int[] reconnectDelaysMs = { 1000, 2000, 5000, 10000, 30000 };
        bool reconnecting;       // reconnect loop is running
        bool connecting;         // a connect attempt is in progress
        bool closing;            // form is closing - stop reconnecting
        int pattern1Index = 0;
        int pattern1Length = 64;
        ushort[] pattern1 = { 0b0000000000000001,
                              0b0000000000000010,
                              0b0000000000000100,
                              0b0000000000001000,
                              0b0000000000010000,
                              0b0000000000100000,
                              0b0000000001000000,
                              0b0000000010000000,
                              0b0000000100000000,
                              0b0000001000000000,
                              0b0000010000000000,
                              0b0000100000000000,
                              0b0001000000000000,
                              0b0010000000000000,
                              0b0100000000000000,
                              0b1000000000000000,
                              0b1010101010101010,
                              0b1010101010101010,
                              0b1010101010101010,
                              0b1010101010101010,
                              0b0101010101010101,
                              0b0101010101010101,
                              0b0101010101010101,
                              0b0101010101010101,
                              0b1111111100000000,
                              0b1111111100000000,
                              0b1111111100000000,
                              0b1111111100000000,
                              0b0000000011111111,
                              0b0000000011111111,
                              0b0000000011111111,
                              0b0000000011111111,
                              0b0000000000000001,
                              0b0000000000000011,
                              0b0000000000000111,
                              0b0000000000001111,
                              0b0000000000011111,
                              0b0000000000111111,
                              0b0000000001111111,
                              0b0000000011111111,
                              0b0000000111111111,
                              0b0000001111111111,
                              0b0000011111111111,
                              0b0000111111111111,
                              0b0001111111111111,
                              0b0011111111111111,
                              0b0111111111111111,
                              0b1111111111111111,
                              0b1111111111111110,
                              0b1111111111111100,
                              0b1111111111111000,
                              0b1111111111110000,
                              0b1111111111100000,
                              0b1111111111000000,
                              0b1111111110000000,
                              0b1111111100000000,
                              0b1111111000000000,
                              0b1111110000000000,
                              0b1111100000000000,
                              0b1111000000000000,
                              0b1110000000000000,
                              0b1100000000000000,
                              0b1000000000000000,
                              0b0000000000000000
        };
        ushort[] curPattern = { 0, 0, 0 };
        ushort[] clickCount = { 0, 0, 0 };
        public Form1()
        {
            InitializeComponent();
            UpdateConnectButton();
        }

        // connect button shows the connection state: green "Connected" or red "Disconnected"
        private void UpdateConnectButton()
        {
            btn_ConnectMQTT.UseVisualStyleBackColor = false;
            btn_ConnectMQTT.BackColor = isConnected ? Color.Green : Color.Red;
            btn_ConnectMQTT.Text = isConnected ? "Connected" : "Disconnected";
        }

        // one connect attempt - true if connected. Runs on the UI thread (no ConfigureAwait(false))
        // so the button can be updated directly
        public async Task<bool> ConnectToBrokerAsync()
        {
            if (connecting)
            {
                return false;
            }
            connecting = true;
            try
            {
                DisposeClient();
                Random random = new Random(DateTime.Now.Millisecond);
                string clientId = "LightDriverMQTT_" + random.Next().ToString();
                // broker and login are in Secrets.cs (not committed - copy Secrets.example.cs)
                string password = Secrets.MqttPassword;
                string username = Secrets.MqttUser;
                string broker = Secrets.MqttBroker;
                var options = new HiveMQClientOptionsBuilder()
                                    .WithBroker(broker)
                                    .WithPort(Secrets.MqttPort)
                                    .WithUserName(username)
                                    .WithPassword(password)
                                    .WithClientId(clientId)
                                    .Build();
                HiveMQClient newClient = new HiveMQClient(options);
                newClient.AfterDisconnect += Client_AfterDisconnect;
                ConnectResult connectResult;
                try
                {
                    connectResult = await newClient.ConnectAsync();
                }
                catch (Exception ex)
                {
                    // broker unreachable, network down, ...
                    System.Diagnostics.Debug.WriteLine("Connect failed! " + ex.Message);
                    newClient.AfterDisconnect -= Client_AfterDisconnect;
                    newClient.Dispose();
                    isConnected = false;
                    return false;
                }
                if (connectResult.ReasonCode == ConnAckReasonCode.Success)
                {
                    client = newClient;
                    isConnected = true;
                    System.Diagnostics.Debug.WriteLine("Connected successfully!");
                    return true;
                }
                System.Diagnostics.Debug.WriteLine("Connect failed! " + connectResult.ToString());
                newClient.AfterDisconnect -= Client_AfterDisconnect;
                newClient.Dispose();
                isConnected = false;
                return false;
            }
            finally
            {
                connecting = false;
                if (!reconnecting)
                {
                    UpdateConnectButton();
                }
            }
        }

        // fired by HiveMQtt on its own thread - hand over to the UI thread
        private void Client_AfterDisconnect(object? sender, AfterDisconnectEventArgs e)
        {
            if (closing || IsDisposed)
            {
                return;
            }
            try
            {
                BeginInvoke(() =>
                {
                    // ignore events from a client that's already been replaced
                    if (!ReferenceEquals(sender, client))
                    {
                        return;
                    }
                    System.Diagnostics.Debug.WriteLine("Disconnected, clean: " + e.CleanDisconnect);
                    ConnectionLost();
                });
            }
            catch (InvalidOperationException)
            {
                // form handle gone (closing)
            }
        }

        // connection dropped (disconnect event or a failed publish) - go red and keep retrying
        private void ConnectionLost()
        {
            isConnected = false;
            UpdateConnectButton();
            _ = ReconnectLoopAsync();
        }

        private async Task ReconnectLoopAsync()
        {
            if (reconnecting || closing)
            {
                return;
            }
            reconnecting = true;
            try
            {
                for (int attempt = 0; !closing; attempt++)
                {
                    int delayMs = reconnectDelaysMs[Math.Min(attempt, reconnectDelaysMs.Length - 1)];
                    await Task.Delay(delayMs);
                    if (closing)
                    {
                        break;
                    }
                    if (await ConnectToBrokerAsync())
                    {
                        break;
                    }
                }
            }
            finally
            {
                reconnecting = false;
                if (!closing)
                {
                    UpdateConnectButton();
                }
            }
        }

        private void DisposeClient()
        {
            if (client == null)
            {
                return;
            }
            client.AfterDisconnect -= Client_AfterDisconnect;
            try
            {
                client.Dispose();
            }
            catch (Exception ex)
            {
                System.Diagnostics.Debug.WriteLine("Client dispose: " + ex.Message);
            }
            client = null;
        }

        // Publish: stop the timer pattern and send the pattern box - 3 x 16 '0'/'1' separated by spaces
        private async void sendPattern_Click(object sender, EventArgs e)
        {
            if (!isConnected || client == null)
            {
                MessageBox.Show("Connect to the MQTT broker before publishing.", "Not Connected", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            // same format the timer sends: three 16 character binary fields, any whitespace between
            string[] fields = txt_PatternToPublish.Text.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
            if (fields.Length != 3 || fields.Any(f => f.Length != 16 || f.Any(c => c != '0' && c != '1')))
            {
                MessageBox.Show("Enter three 16 digit binary values (0 and 1 only) separated by spaces, e.g.\n\n1010101010101010 0000111100001111 1111000011110000",
                                "Invalid Pattern", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                txt_PatternToPublish.Focus();
                return;
            }
            string payloadStr = "";
            for (int fldIdx = 0; fldIdx < 3; fldIdx++)
            {
                System.Diagnostics.Debug.WriteLine($"Field {fldIdx}: {fields[fldIdx]}");
                payloadStr += fields[fldIdx] + " ";
            }
            //payloadStr = payloadStr.TrimEnd();   // remove the trailing space
            txt_PatternToPublish.Text = payloadStr;   // show it tidied up
            //System.Diagnostics.Debug.WriteLine("Publishing>" + payloadStr + "<");
            // the timer would overwrite the pattern on its next tick
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;

            try
            {
                await client.PublishAsync("MQTTXMAS/Command", payloadStr);
            }
            catch (Exception ex)
            {
                System.Diagnostics.Debug.WriteLine("Publish failed: " + ex.Message);
                ConnectionLost();
            }
        }

        private async void connectMQTT_Click(object sender, EventArgs e)
        {
            // already connected, or the reconnect loop is already on it
            if (isConnected || reconnecting || connecting)
            {
                return;
            }
            if (!await ConnectToBrokerAsync())
            {
                // first connect failed - nothing to resume, so stop the timer
                delayTimer.Enabled = false;
                btn_StartTimer.Text = "Start Timer";
                btn_StartTimer.BackColor = Color.Red;
            }
        }

        private async void DelayTimer_Tick(object sender, EventArgs e)
        {
            String payloadStr;
            if (!isConnected || client == null)
            {
                if (reconnecting)
                {
                    return;   // keep the timer running, the pattern resumes once reconnected
                }
                delayTimer.Enabled = false;
                counter = 0;
                btn_StartTimer.Text = "Start Timer";
                btn_StartTimer.BackColor = Color.Red;
                return;
            }
            if (counter < 0)
            {
                //messageVal[0] = 0x0000;
                messageVal[1] = 0x0000;
                messageVal[2] = 0x0000;
            }
            else
            {
                //messageVal[0] = (UInt16)(messageVal[0] | (1 << counter));
                messageVal[1] = (UInt16)((0x0000 | (1 << counter)));
                messageVal[2] = (UInt16)((0x0000 | (1 << (15 - counter))));
            }
            if (pattern1Index >= pattern1Length)
                pattern1Index = 0;
            messageVal[0] = pattern1[pattern1Index++];
            payloadStr = "";
            for (int idx = 0; idx < 3; idx++)
            {
                payloadStr += messageVal[idx].ToString("B16") + " ";
            }

            try
            {
                //System.Diagnostics.Debug.WriteLine("Publishing>" + payloadStr + "<");
                await client.PublishAsync("MQTTXMAS/Command", payloadStr);
            }
            catch (Exception ex)
            {
                // connection dropped between ticks - retry the same frame after reconnecting
                System.Diagnostics.Debug.WriteLine("Publish failed: " + ex.Message);
                ConnectionLost();
                return;
            }
            //System.Diagnostics.Debug.WriteLine(counter.ToString() + " " +payloadStr);

            counter = counter + 1 < 16 ? counter + 1 : -1;
        }
        private void startTimer_Click(object sender, EventArgs e)
        {
            if (delayTimer.Enabled)
            {
                delayTimer.Enabled = false;
                btn_StartTimer.Text = "Start Timer";
                btn_StartTimer.BackColor = Color.Red;
            }
            else
            {
                if (!isConnected || client == null)
                {
                    MessageBox.Show("Connect to the MQTT broker before starting the timer.", "Not Connected", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    return;
                }

                delayTimer.Enabled = true;
                btn_StartTimer.Text = "Stop Timer";
                btn_StartTimer.BackColor = Color.Green;
            }
        }

        // disconnect cleanly on exit so the broker doesn't wait for a keep-alive timeout
        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            closing = true;
            delayTimer.Enabled = false;
            HiveMQClient? c = client;
            if (c != null)
            {
                c.AfterDisconnect -= Client_AfterDisconnect;
                if (isConnected)
                {
                    try
                    {
                        // off the UI thread so it can't deadlock waiting for this thread
                        Task.Run(() => c.DisconnectAsync()).Wait(2000);
                    }
                    catch (Exception ex)
                    {
                        System.Diagnostics.Debug.WriteLine("Disconnect on close: " + ex.Message);
                    }
                }
                DisposeClient();
            }
            base.OnFormClosing(e);
        }

        public static string ReverseString(string input)
        {
            if (string.IsNullOrEmpty(input)) return input;

            char[] chars = input.ToCharArray();
            Array.Reverse(chars);
            return new string(chars);
        }

        private void setDelay_ValueChanged(object sender, EventArgs e)
        {
            frameDelay = (int)nUD_SetDelay.Value;
            delayTimer.Interval = frameDelay;
        }

        private async void button1_Click(object sender, EventArgs e)
        {
            if (clickCount[0] > 16)
            {
                clickCount[0] = 0;
                curPattern[0] = 0;
            }
            else
            {
                curPattern[0] = (ushort)((1 << (16 - clickCount[0])));
            }
            clickCount[0]++;
            txt_PatternToPublish.Text = curPattern[0].ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            //System.Diagnostics.Debug.WriteLine("Publishing>" + txt_PatternToPublish.Text + "<");
            // the timer would overwrite the pattern on its next tick
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;

            try
            {
                await client.PublishAsync("MQTTXMAS/Command", txt_PatternToPublish.Text);
            }
            catch (Exception ex)
            {
                System.Diagnostics.Debug.WriteLine("Publish failed: " + ex.Message);
                ConnectionLost();
            }
        }

        private void Form1_Load(object sender, EventArgs e)
        {

        }
        private async void SendPattern(string pattern)
        {
            txt_PatternToPublish.Text = pattern;
            //System.Diagnostics.Debug.WriteLine("Publishing>" + txt_PatternToPublish.Text + "<");
            // the timer would overwrite the pattern on its next tick
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            try
            {
                await client.PublishAsync("MQTTXMAS/Command", txt_PatternToPublish.Text);
            }
            catch (Exception ex)
            {
                System.Diagnostics.Debug.WriteLine("Publish failed: " + ex.Message);
                ConnectionLost();
            }
        }
        private void AllGray() 
        {
            btn_LED_0_01.BackColor = Color.Gray;
            btn_LED_0_02.BackColor = Color.Gray;
            btn_LED_0_03.BackColor = Color.Gray;
            btn_LED_0_04.BackColor = Color.Gray;
            btn_LED_0_05.BackColor = Color.Gray;
            btn_LED_0_06.BackColor = Color.Gray;
            btn_LED_0_07.BackColor = Color.Gray;
            btn_LED_0_08.BackColor = Color.Gray;
            btn_LED_0_09.BackColor = Color.Gray;
            btn_LED_0_10.BackColor = Color.Gray;
            btn_LED_0_11.BackColor = Color.Gray;
            btn_LED_0_12.BackColor = Color.Gray;
            btn_LED_0_13.BackColor = Color.Gray;
            btn_LED_0_14.BackColor = Color.Gray;
            btn_LED_0_15.BackColor = Color.Gray;
            btn_LED_0_16.BackColor = Color.Gray;
        }
        private async void btn_LED_0_01_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_01.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_01.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_01.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_01_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_02_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_02.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_02.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_02.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_02_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_03_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_03.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_03.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_03.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_03_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_04_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_04.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_04.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_04.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_04_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_05_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_05.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_05.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_05.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_05_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_06_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_06.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_06.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_06.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_06_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_07_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_07.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_07.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_07.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_07_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_08_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_08.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_08.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_08.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_08_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_09_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_09.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_09.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_09.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_09_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_10_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_10.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_10.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_10.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_10_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_11_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_11.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_11.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_11.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_11_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            //System.Diagnostics.Debug.WriteLine("Publishing>" + txt_PatternToPublish.Text + "<");
            // the timer would overwrite the pattern on its next tick
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_12_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_12.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_12.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_12.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_12_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            //System.Diagnostics.Debug.WriteLine("Publishing>" + txt_PatternToPublish.Text + "<");
            // the timer would overwrite the pattern on its next tick
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_13_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_13.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_13.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_13.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_13_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            //System.Diagnostics.Debug.WriteLine("Publishing>" + txt_PatternToPublish.Text + "<");
            // the timer would overwrite the pattern on its next tick
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_14_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_14.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_14.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_14.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_14_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            //System.Diagnostics.Debug.WriteLine("Publishing>" + txt_PatternToPublish.Text + "<");
            // the timer would overwrite the pattern on its next tick
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_15_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_15.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_15.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_15.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_15_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            //System.Diagnostics.Debug.WriteLine("Publishing>" + txt_PatternToPublish.Text + "<");
            // the timer would overwrite the pattern on its next tick
            //System.Diagnostics.Debug.WriteLine("Publishing>" + txt_PatternToPublish.Text + "<");
            // the timer would overwrite the pattern on its next tick
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }

        private async void btn_LED_0_16_Click(object sender, EventArgs e)
        {
            // remember the state first - AllGray() resets every button, this one included
            bool wasOn = btn_LED_0_16.BackColor == Color.Red;
            AllGray();
            if (wasOn)
            {
                btn_LED_0_16.BackColor = Color.Gray;
                txt_PatternToPublish.Text = LED_00_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            else
            {
                btn_LED_0_16.BackColor = Color.Red;
                txt_PatternToPublish.Text = LED_16_1.ToString("B16") + " " + curPattern[1].ToString("B16") + " " + curPattern[2].ToString("B16") + " ";
            }
            //System.Diagnostics.Debug.WriteLine("Publishing>" + txt_PatternToPublish.Text + "<");
            // the timer would overwrite the pattern on its next tick
            //System.Diagnostics.Debug.WriteLine("Publishing>" + txt_PatternToPublish.Text + "<");
            // the timer would overwrite the pattern on its next tick
            delayTimer.Enabled = false;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.BackColor = Color.Red;
            SendPattern(txt_PatternToPublish.Text);
        }
    }
}
