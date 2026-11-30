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
            ((System.ComponentModel.ISupportInitialize)nUD_SetDelay).BeginInit();
            SuspendLayout();
            // 
            // btn_PublishPattern
            // 
            btn_PublishPattern.Location = new Point(12, 96);
            btn_PublishPattern.Name = "btn_PublishPattern";
            btn_PublishPattern.Size = new Size(140, 34);
            btn_PublishPattern.TabIndex = 0;
            btn_PublishPattern.Text = "Publish";
            btn_PublishPattern.UseVisualStyleBackColor = true;
            btn_PublishPattern.Click += sendPattern_Click;
            // 
            // btn_ConnectMQTT
            // 
            btn_ConnectMQTT.Location = new Point(12, 12);
            btn_ConnectMQTT.Name = "btn_ConnectMQTT";
            btn_ConnectMQTT.Size = new Size(140, 34);
            btn_ConnectMQTT.TabIndex = 1;
            btn_ConnectMQTT.Text = "Disconnected";
            btn_ConnectMQTT.UseVisualStyleBackColor = true;
            btn_ConnectMQTT.Click += connectMQTT_Click;
            // 
            // btn_StartTimer
            // 
            btn_StartTimer.BackColor = Color.Red;
            btn_StartTimer.Location = new Point(173, 12);
            btn_StartTimer.Name = "btn_StartTimer";
            btn_StartTimer.Size = new Size(140, 34);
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
            nUD_SetDelay.Location = new Point(392, 14);
            nUD_SetDelay.Maximum = new decimal(new int[] { 2500, 0, 0, 0 });
            nUD_SetDelay.Minimum = new decimal(new int[] { 100, 0, 0, 0 });
            nUD_SetDelay.Name = "nUD_SetDelay";
            nUD_SetDelay.Size = new Size(112, 31);
            nUD_SetDelay.TabIndex = 3;
            nUD_SetDelay.Value = new decimal(new int[] { 250, 0, 0, 0 });
            nUD_SetDelay.ValueChanged += setDelay_ValueChanged;
            // 
            // label1
            // 
            label1.AutoSize = true;
            label1.Location = new Point(330, 17);
            label1.Name = "label1";
            label1.Size = new Size(56, 25);
            label1.TabIndex = 4;
            label1.Text = "Delay";
            // 
            // txt_PatternToPublish
            // 
            txt_PatternToPublish.Font = new Font("Consolas", 10F);
            txt_PatternToPublish.Location = new Point(158, 100);
            txt_PatternToPublish.Name = "txt_PatternToPublish";
            txt_PatternToPublish.Size = new Size(596, 31);
            txt_PatternToPublish.TabIndex = 5;
            txt_PatternToPublish.Text = "0000000000000000 0000000000000000 0000000000000000";
            // 
            // button1
            // 
            button1.Location = new Point(164, 149);
            button1.Name = "button1";
            button1.Size = new Size(112, 34);
            button1.TabIndex = 6;
            button1.Text = "button1";
            button1.UseVisualStyleBackColor = true;
            button1.Click += button1_Click;
            // 
            // button2
            // 
            button2.Location = new Point(351, 149);
            button2.Name = "button2";
            button2.Size = new Size(112, 34);
            button2.TabIndex = 7;
            button2.Text = "button2";
            button2.UseVisualStyleBackColor = true;
            // 
            // button3
            // 
            button3.Location = new Point(533, 149);
            button3.Name = "button3";
            button3.Size = new Size(112, 34);
            button3.TabIndex = 8;
            button3.Text = "button3";
            button3.UseVisualStyleBackColor = true;
            // 
            // Form1
            // 
            AcceptButton = btn_PublishPattern;
            AutoScaleDimensions = new SizeF(10F, 25F);
            AutoScaleMode = AutoScaleMode.Font;
            ClientSize = new Size(800, 450);
            Controls.Add(button3);
            Controls.Add(button2);
            Controls.Add(button1);
            Controls.Add(txt_PatternToPublish);
            Controls.Add(label1);
            Controls.Add(nUD_SetDelay);
            Controls.Add(btn_StartTimer);
            Controls.Add(btn_ConnectMQTT);
            Controls.Add(btn_PublishPattern);
            Name = "Form1";
            Text = "Form1";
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
    }
}
