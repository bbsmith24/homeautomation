namespace LightDriverMQTT
{
    partial class Form1
    {
        /// <summary>
        ///  Required designer variable.
        /// </summary>
        private System.ComponentModel.IContainer components = null;

        /// <summary>
        ///  Clean up any resources being used.
        /// </summary>
        /// <param name="disposing">true if managed resources should be disposed; otherwise, false.</param>
        protected override void Dispose(bool disposing)
        {
            if (disposing && (components != null))
            {
                components.Dispose();
            }
            base.Dispose(disposing);
        }

        #region Windows Form Designer generated code

        /// <summary>
        ///  Required method for Designer support - do not modify
        ///  the contents of this method with the code editor.
        /// </summary>
        private void InitializeComponent()
        {
            components = new System.ComponentModel.Container();
            btn_PublishPattern = new Button();
            btn_ConnectMQTT = new Button();
            btn_StartTimer = new Button();
            delayTimer = new System.Windows.Forms.Timer(components);
            nUD_SetDelay = new NumericUpDown();
            label1 = new Label();
            txt_PatternToPublish = new TextBox();
            button1 = new Button();
            button2 = new Button();
            button3 = new Button();
            btn_LED_0_01 = new Button();
            btn_LED_0_02 = new Button();
            btn_LED_0_03 = new Button();
            btn_LED_0_04 = new Button();
            btn_LED_0_05 = new Button();
            btn_LED_0_06 = new Button();
            btn_LED_0_07 = new Button();
            btn_LED_0_08 = new Button();
            btn_LED_0_09 = new Button();
            btn_LED_0_10 = new Button();
            btn_LED_0_11 = new Button();
            btn_LED_0_12 = new Button();
            btn_LED_0_13 = new Button();
            btn_LED_0_14 = new Button();
            btn_LED_0_15 = new Button();
            btn_LED_0_16 = new Button();
            ((System.ComponentModel.ISupportInitialize)nUD_SetDelay).BeginInit();
            SuspendLayout();
            // 
            // btn_PublishPattern
            // 
            btn_PublishPattern.Location = new Point(8, 35);
            btn_PublishPattern.Margin = new Padding(2);
            btn_PublishPattern.Name = "btn_PublishPattern";
            btn_PublishPattern.Size = new Size(98, 23);
            btn_PublishPattern.TabIndex = 0;
            btn_PublishPattern.Text = "Publish";
            btn_PublishPattern.UseVisualStyleBackColor = true;
            btn_PublishPattern.Click += sendPattern_Click;
            // 
            // btn_ConnectMQTT
            // 
            btn_ConnectMQTT.Location = new Point(8, 7);
            btn_ConnectMQTT.Margin = new Padding(2);
            btn_ConnectMQTT.Name = "btn_ConnectMQTT";
            btn_ConnectMQTT.Size = new Size(98, 24);
            btn_ConnectMQTT.TabIndex = 1;
            btn_ConnectMQTT.Text = "Disconnected";
            btn_ConnectMQTT.UseVisualStyleBackColor = true;
            btn_ConnectMQTT.Click += connectMQTT_Click;
            // 
            // btn_StartTimer
            // 
            btn_StartTimer.BackColor = Color.Red;
            btn_StartTimer.Location = new Point(121, 7);
            btn_StartTimer.Margin = new Padding(2);
            btn_StartTimer.Name = "btn_StartTimer";
            btn_StartTimer.Size = new Size(98, 24);
            btn_StartTimer.TabIndex = 2;
            btn_StartTimer.Text = "Start Timer";
            btn_StartTimer.UseVisualStyleBackColor = false;
            btn_StartTimer.Click += startTimer_Click;
            // 
            // delayTimer
            // 
            delayTimer.Interval = 500;
            delayTimer.Tick += DelayTimer_Tick;
            // 
            // nUD_SetDelay
            // 
            nUD_SetDelay.Increment = new decimal(new int[] { 10, 0, 0, 0 });
            nUD_SetDelay.Location = new Point(274, 8);
            nUD_SetDelay.Margin = new Padding(2);
            nUD_SetDelay.Maximum = new decimal(new int[] { 5000, 0, 0, 0 });
            nUD_SetDelay.Minimum = new decimal(new int[] { 10, 0, 0, 0 });
            nUD_SetDelay.Name = "nUD_SetDelay";
            nUD_SetDelay.Size = new Size(78, 23);
            nUD_SetDelay.TabIndex = 3;
            nUD_SetDelay.Value = new decimal(new int[] { 250, 0, 0, 0 });
            nUD_SetDelay.ValueChanged += setDelay_ValueChanged;
            // 
            // label1
            // 
            label1.AutoSize = true;
            label1.Location = new Point(231, 10);
            label1.Margin = new Padding(2, 0, 2, 0);
            label1.Name = "label1";
            label1.Size = new Size(36, 15);
            label1.TabIndex = 4;
            label1.Text = "Delay";
            // 
            // txt_PatternToPublish
            // 
            txt_PatternToPublish.Font = new Font("Consolas", 10F);
            txt_PatternToPublish.Location = new Point(111, 35);
            txt_PatternToPublish.Margin = new Padding(2);
            txt_PatternToPublish.Name = "txt_PatternToPublish";
            txt_PatternToPublish.Size = new Size(418, 23);
            txt_PatternToPublish.TabIndex = 5;
            txt_PatternToPublish.Text = "0000000000000000 0000000000000000 0000000000000000";
            // 
            // button1
            // 
            button1.Location = new Point(67, 64);
            button1.Margin = new Padding(2);
            button1.Name = "button1";
            button1.Size = new Size(103, 26);
            button1.TabIndex = 6;
            button1.Text = "increment 1";
            button1.UseVisualStyleBackColor = true;
            button1.Click += button1_Click;
            // 
            // button2
            // 
            button2.Location = new Point(231, 64);
            button2.Margin = new Padding(2);
            button2.Name = "button2";
            button2.Size = new Size(78, 26);
            button2.TabIndex = 7;
            button2.Text = "increment 2";
            button2.UseVisualStyleBackColor = true;
            button2.Click += button2_Click;
            // 
            // button3
            // 
            button3.Location = new Point(351, 64);
            button3.Margin = new Padding(2);
            button3.Name = "button3";
            button3.Size = new Size(78, 26);
            button3.TabIndex = 8;
            button3.Text = "increment 3";
            button3.UseVisualStyleBackColor = true;
            button3.Click += button3_Click;
            // 
            // btn_LED_0_01
            // 
            btn_LED_0_01.BackColor = Color.Gray;
            btn_LED_0_01.Location = new Point(67, 97);
            btn_LED_0_01.Name = "btn_LED_0_01";
            btn_LED_0_01.Size = new Size(27, 23);
            btn_LED_0_01.TabIndex = 9;
            btn_LED_0_01.Text = "01";
            btn_LED_0_01.UseVisualStyleBackColor = false;
            btn_LED_0_01.Click += btn_LED_0_01_Click;
            // 
            // btn_LED_0_02
            // 
            btn_LED_0_02.BackColor = Color.Gray;
            btn_LED_0_02.Location = new Point(92, 97);
            btn_LED_0_02.Name = "btn_LED_0_02";
            btn_LED_0_02.Size = new Size(27, 23);
            btn_LED_0_02.TabIndex = 10;
            btn_LED_0_02.Text = "02";
            btn_LED_0_02.UseVisualStyleBackColor = false;
            btn_LED_0_02.Click += btn_LED_0_02_Click;
            // 
            // btn_LED_0_03
            // 
            btn_LED_0_03.BackColor = Color.Gray;
            btn_LED_0_03.Location = new Point(118, 97);
            btn_LED_0_03.Name = "btn_LED_0_03";
            btn_LED_0_03.Size = new Size(27, 23);
            btn_LED_0_03.TabIndex = 11;
            btn_LED_0_03.Text = "03";
            btn_LED_0_03.UseVisualStyleBackColor = false;
            btn_LED_0_03.Click += btn_LED_0_03_Click;
            // 
            // btn_LED_0_04
            // 
            btn_LED_0_04.BackColor = Color.Gray;
            btn_LED_0_04.Location = new Point(143, 97);
            btn_LED_0_04.Name = "btn_LED_0_04";
            btn_LED_0_04.Size = new Size(27, 23);
            btn_LED_0_04.TabIndex = 12;
            btn_LED_0_04.Text = "04";
            btn_LED_0_04.UseVisualStyleBackColor = false;
            btn_LED_0_04.Click += btn_LED_0_04_Click;
            // 
            // btn_LED_0_05
            // 
            btn_LED_0_05.BackColor = Color.Gray;
            btn_LED_0_05.Location = new Point(67, 118);
            btn_LED_0_05.Name = "btn_LED_0_05";
            btn_LED_0_05.Size = new Size(27, 23);
            btn_LED_0_05.TabIndex = 13;
            btn_LED_0_05.Text = "05";
            btn_LED_0_05.UseVisualStyleBackColor = false;
            btn_LED_0_05.Click += btn_LED_0_05_Click;
            // 
            // btn_LED_0_06
            // 
            btn_LED_0_06.BackColor = Color.Gray;
            btn_LED_0_06.Location = new Point(92, 118);
            btn_LED_0_06.Name = "btn_LED_0_06";
            btn_LED_0_06.Size = new Size(27, 23);
            btn_LED_0_06.TabIndex = 14;
            btn_LED_0_06.Text = "06";
            btn_LED_0_06.UseVisualStyleBackColor = false;
            btn_LED_0_06.Click += btn_LED_0_06_Click;
            // 
            // btn_LED_0_07
            // 
            btn_LED_0_07.BackColor = Color.Gray;
            btn_LED_0_07.Location = new Point(118, 118);
            btn_LED_0_07.Name = "btn_LED_0_07";
            btn_LED_0_07.Size = new Size(27, 23);
            btn_LED_0_07.TabIndex = 15;
            btn_LED_0_07.Text = "07";
            btn_LED_0_07.UseVisualStyleBackColor = false;
            btn_LED_0_07.Click += btn_LED_0_07_Click;
            // 
            // btn_LED_0_08
            // 
            btn_LED_0_08.BackColor = Color.Gray;
            btn_LED_0_08.Location = new Point(143, 118);
            btn_LED_0_08.Name = "btn_LED_0_08";
            btn_LED_0_08.Size = new Size(27, 23);
            btn_LED_0_08.TabIndex = 16;
            btn_LED_0_08.Text = "08";
            btn_LED_0_08.UseVisualStyleBackColor = false;
            btn_LED_0_08.Click += btn_LED_0_08_Click;
            // 
            // btn_LED_0_09
            // 
            btn_LED_0_09.BackColor = Color.Gray;
            btn_LED_0_09.Location = new Point(67, 139);
            btn_LED_0_09.Name = "btn_LED_0_09";
            btn_LED_0_09.Size = new Size(27, 23);
            btn_LED_0_09.TabIndex = 17;
            btn_LED_0_09.Text = "09";
            btn_LED_0_09.UseVisualStyleBackColor = false;
            btn_LED_0_09.Click += btn_LED_0_09_Click;
            // 
            // btn_LED_0_10
            // 
            btn_LED_0_10.BackColor = Color.Gray;
            btn_LED_0_10.Location = new Point(92, 139);
            btn_LED_0_10.Name = "btn_LED_0_10";
            btn_LED_0_10.Size = new Size(27, 23);
            btn_LED_0_10.TabIndex = 18;
            btn_LED_0_10.Text = "10";
            btn_LED_0_10.UseVisualStyleBackColor = false;
            btn_LED_0_10.Click += btn_LED_0_10_Click;
            // 
            // btn_LED_0_11
            // 
            btn_LED_0_11.BackColor = Color.Gray;
            btn_LED_0_11.Location = new Point(118, 139);
            btn_LED_0_11.Name = "btn_LED_0_11";
            btn_LED_0_11.Size = new Size(27, 23);
            btn_LED_0_11.TabIndex = 19;
            btn_LED_0_11.Text = "11";
            btn_LED_0_11.UseVisualStyleBackColor = false;
            btn_LED_0_11.Click += btn_LED_0_11_Click;
            // 
            // btn_LED_0_12
            // 
            btn_LED_0_12.BackColor = Color.Gray;
            btn_LED_0_12.Location = new Point(143, 139);
            btn_LED_0_12.Name = "btn_LED_0_12";
            btn_LED_0_12.Size = new Size(27, 23);
            btn_LED_0_12.TabIndex = 20;
            btn_LED_0_12.Text = "12";
            btn_LED_0_12.UseVisualStyleBackColor = false;
            btn_LED_0_12.Click += btn_LED_0_12_Click;
            // 
            // btn_LED_0_13
            // 
            btn_LED_0_13.BackColor = Color.Gray;
            btn_LED_0_13.Location = new Point(67, 160);
            btn_LED_0_13.Name = "btn_LED_0_13";
            btn_LED_0_13.Size = new Size(27, 23);
            btn_LED_0_13.TabIndex = 21;
            btn_LED_0_13.Text = "13";
            btn_LED_0_13.UseVisualStyleBackColor = false;
            btn_LED_0_13.Click += btn_LED_0_13_Click;
            // 
            // btn_LED_0_14
            // 
            btn_LED_0_14.BackColor = Color.Gray;
            btn_LED_0_14.Location = new Point(92, 160);
            btn_LED_0_14.Name = "btn_LED_0_14";
            btn_LED_0_14.Size = new Size(27, 23);
            btn_LED_0_14.TabIndex = 22;
            btn_LED_0_14.Text = "14";
            btn_LED_0_14.UseVisualStyleBackColor = false;
            btn_LED_0_14.Click += btn_LED_0_14_Click;
            // 
            // btn_LED_0_15
            // 
            btn_LED_0_15.BackColor = Color.Gray;
            btn_LED_0_15.Location = new Point(118, 160);
            btn_LED_0_15.Name = "btn_LED_0_15";
            btn_LED_0_15.Size = new Size(27, 23);
            btn_LED_0_15.TabIndex = 23;
            btn_LED_0_15.Text = "15";
            btn_LED_0_15.UseVisualStyleBackColor = false;
            btn_LED_0_15.Click += btn_LED_0_15_Click;
            // 
            // btn_LED_0_16
            // 
            btn_LED_0_16.BackColor = Color.Gray;
            btn_LED_0_16.Location = new Point(143, 160);
            btn_LED_0_16.Name = "btn_LED_0_16";
            btn_LED_0_16.Size = new Size(27, 23);
            btn_LED_0_16.TabIndex = 24;
            btn_LED_0_16.Text = "16";
            btn_LED_0_16.UseVisualStyleBackColor = false;
            btn_LED_0_16.Click += btn_LED_0_16_Click;
            // 
            // Form1
            // 
            AcceptButton = btn_PublishPattern;
            AutoScaleDimensions = new SizeF(7F, 15F);
            AutoScaleMode = AutoScaleMode.Font;
            ClientSize = new Size(560, 270);
            Controls.Add(btn_LED_0_16);
            Controls.Add(btn_LED_0_15);
            Controls.Add(btn_LED_0_14);
            Controls.Add(btn_LED_0_13);
            Controls.Add(btn_LED_0_12);
            Controls.Add(btn_LED_0_11);
            Controls.Add(btn_LED_0_10);
            Controls.Add(btn_LED_0_09);
            Controls.Add(btn_LED_0_08);
            Controls.Add(btn_LED_0_07);
            Controls.Add(btn_LED_0_06);
            Controls.Add(btn_LED_0_05);
            Controls.Add(btn_LED_0_04);
            Controls.Add(btn_LED_0_03);
            Controls.Add(btn_LED_0_02);
            Controls.Add(btn_LED_0_01);
            Controls.Add(button3);
            Controls.Add(button2);
            Controls.Add(button1);
            Controls.Add(txt_PatternToPublish);
            Controls.Add(label1);
            Controls.Add(nUD_SetDelay);
            Controls.Add(btn_StartTimer);
            Controls.Add(btn_ConnectMQTT);
            Controls.Add(btn_PublishPattern);
            Margin = new Padding(2);
            Name = "Form1";
            Text = "Christmas Light Driver";
            Load += Form1_Load;
            ((System.ComponentModel.ISupportInitialize)nUD_SetDelay).EndInit();
            ResumeLayout(false);
            PerformLayout();
        }

        #endregion

        private Button btn_PublishPattern;
        private Button btn_ConnectMQTT;
        private Button btn_StartTimer;
        private System.Windows.Forms.Timer delayTimer;
        private NumericUpDown nUD_SetDelay;
        private Label label1;
        private TextBox txt_PatternToPublish;
        private Button button1;
        private Button button2;
        private Button button3;
        private Button btn_LED_0_01;
        private Button btn_LED_0_02;
        private Button btn_LED_0_03;
        private Button btn_LED_0_04;
        private Button btn_LED_0_05;
        private Button btn_LED_0_06;
        private Button btn_LED_0_07;
        private Button btn_LED_0_08;
        private Button btn_LED_0_09;
        private Button btn_LED_0_10;
        private Button btn_LED_0_11;
        private Button btn_LED_0_12;
        private Button btn_LED_0_13;
        private Button btn_LED_0_14;
        private Button btn_LED_0_15;
        private Button btn_LED_0_16;
    }
}
